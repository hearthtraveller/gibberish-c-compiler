#include "analyzer_impl.hpp"

#include <algorithm>

namespace gibc::semantic
{
  using namespace ast;
  using K = ValueKind;

  TypeRef Analyzer::call(CallExpr &v)
  {
    auto arguments = [&](const std::vector<TypeRef> &types, size_t offset = 0)
    {
      if (v.arguments.size() != types.size() - offset)
        fail(v.range, "argument count mismatch");
      for (size_t i = 0; i < v.arguments.size(); ++i)
        expression(*v.arguments[i], types[i + offset]);
    };
    if (auto *name = dynamic_cast<VariableExpr *>(v.callee.get()))
    {
      if (name->name.text == "input")
      {
        if (v.arguments.size() > 1)
          fail(v.range, "input accepts at most one prompt string");
        if (!v.arguments.empty())
          expression(*v.arguments[0], valueType(K::Str));
        v.resolvedKind = CallExpr::Kind::Input;
        return valueType(K::Tuple, {valueType(K::Bool), valueType(K::Str)});
      }
      if (name->name.text == "print" || name->name.text == "error")
      {
        if (v.arguments.empty())
          fail(v.range, "output requires a format string");
        expression(*v.arguments[0], valueType(K::Str));
        for (size_t i = 1; i < v.arguments.size(); ++i)
          expression(*v.arguments[i]);
        v.resolvedKind = CallExpr::Kind::Output;
        v.resolvedTarget = name->name.text == "error";
        return valueType(K::Unit);
      }
      const auto signature = variable(name->name);
      if (signature->kind != K::Function)
        fail(v.range, "callee is not a function");
      v.callee->inferredType = signature;
      const auto &fn = model.functions.at(*name->name.symbol);
      v.resolvedTarget = *name->name.symbol;
      arguments(fn.parameters);
      return fn.result;
    }
    if (auto *path = dynamic_cast<PathExpr *>(v.callee.get()))
    {
      const auto name = path->path.owner.text + "::" + path->path.member.text;
      const auto function = model.callableNames.find(name);
      if (function != model.callableNames.end())
      {
        const auto &fn = model.functions.at(function->second);
        v.resolvedTarget = function->second;
        arguments(fn.parameters);
        return fn.result;
      }
      const auto found = model.definitions.find(path->path.owner.text);
      if (found == model.definitions.end() || found->second.type->kind != K::Enum)
        fail(v.range, "unknown callable '" + name + "'");
      const auto &definition = found->second;
      const auto variant = std::find(definition.variants.begin(), definition.variants.end(), path->path.member.text);
      if (variant == definition.variants.end())
        fail(v.range, "unknown enum variant");
      const auto i = static_cast<size_t>(variant - definition.variants.begin());
      const auto payload = definition.payloads[i];
      if (payload->kind != K::Tuple)
        fail(v.range, "record variant requires record syntax");
      if (payload->elements.size() == 1 && !v.trailingComma)
        fail(v.range, "single-field variant requires a trailing comma");
      arguments(payload->elements);
      v.resolvedKind = CallExpr::Kind::Variant;
      v.resolvedTarget = i;
      return definition.type;
    }
    auto *member = dynamic_cast<MemberExpr *>(v.callee.get());
    if (!member)
      fail(v.range, "unsupported callee");
    expression(*member->object);
    const auto receiver = member->object->inferredType;
    const auto &name = member->member.text;
    if (receiver->kind == K::Struct)
    {
      const auto found = model.callableNames.find(receiver->name + "::" + name);
      if (found == model.callableNames.end())
        fail(v.range, "unknown method '" + name + "'");
      const auto &fn = model.functions.at(found->second);
      if (!fn.syntax->receiver)
        fail(v.range, "associated function requires qualified syntax");
      arguments(fn.parameters, 1);
      v.resolvedKind = CallExpr::Kind::Method;
      v.resolvedTarget = found->second;
      return fn.result;
    }
    const auto builtin = method(receiver, name, v.range);
    arguments(builtin.parameters);
    v.resolvedKind = CallExpr::Kind::Builtin;
    v.resolvedTarget = builtin.id;
    return builtin.result;
  }

  TypeRef Analyzer::target(Expr &expr)
  {
    if (auto *v = dynamic_cast<VariableExpr *>(&expr))
      return expr.inferredType = variable(v->name, true);
    if (auto *v = dynamic_cast<SelfExpr *>(&expr))
    {
      Name self{"self", v->range, {}};
      const auto t = variable(self, true);
      v->symbol = self.symbol;
      return expr.inferredType = t;
    }
    const auto t = expression(expr);
    if (auto *v = dynamic_cast<MemberExpr *>(&expr))
    {
      if (v->object->inferredType->kind == K::Struct)
        return t;
    }
    if (auto *v = dynamic_cast<IndexExpr *>(&expr))
    {
      if (v->object->inferredType->kind == K::List || v->object->inferredType->kind == K::Dict)
        return t;
    }
    fail(expr.range, "assignment target is immutable or not a writable location");
  }

  TypeRef Analyzer::block(Block &body, TypeRef expected)
  {
    symbols.enterScope();
    const auto outerReachable = flowReachable;
    bool reachable = flowReachable;
    for (auto &stmt : body.statements)
    {
      flowReachable = reachable;
      const auto fallsThrough = statement(*stmt);
      stmt->alwaysExits = !fallsThrough;
      reachable = reachable && fallsThrough;
    }
    flowReachable = reachable;
    auto result = body.tail ? expression(*body.tail, reachable ? expected : TypeRef{}) : valueType(K::Unit);
    flowReachable = outerReachable;
    symbols.leaveScope();
    return reachable ? result : valueType(K::Never);
  }

  bool Analyzer::statement(Stmt &stmt)
  {
    if (auto *v = dynamic_cast<DeclStmt *>(&stmt))
    {
      const auto expected = v->annotation ? type(*v->annotation) : TypeRef{};
      if (expected)
        validateKey(expected, v->range);
      const auto t = expression(*v->initializer, expected);
      if (t->kind == K::Function)
        fail(v->range, "function values are not supported");
      std::set<std::string> names;
      if (t->kind != K::Never)
        pattern(*v->pattern, t, v->kind == BindingKind::Var, false, names);
      return t->kind != K::Never;
    }
    if (auto *v = dynamic_cast<AssignStmt *>(&stmt))
    {
      const auto targetFlow = target(*v->target);
      const auto t = v->target->inferredType;
      const auto value = expression(*v->value, t);
      if (v->op != AssignOp::Assign && !integerType(t) && t->kind != K::F64 &&
          !(v->op == AssignOp::Add && t->kind == K::Str))
        fail(v->range, "invalid compound assignment");
      return value->kind != K::Never && targetFlow->kind != K::Never;
    }
    if (auto *v = dynamic_cast<ExprStmt *>(&stmt))
      return expression(*v->expression)->kind != K::Never;
    if (auto *v = dynamic_cast<ReturnStmt *>(&stmt))
    {
      require(v->value ? expression(*v->value, returnType) : valueType(K::Unit), returnType, v->range);
      return false;
    }
    if (auto *v = dynamic_cast<WhileStmt *>(&stmt))
    {
      const auto condition = expression(*v->condition, valueType(K::Bool));
      const auto outerReachable = flowReachable;
      flowReachable = flowReachable && condition->kind != K::Never;
      loopBreaks.push_back(false);
      block(v->body);
      const bool exits = loopBreaks.back();
      loopBreaks.pop_back();
      flowReachable = outerReachable;
      const auto *constant = dynamic_cast<BoolLiteral *>(v->condition.get());
      return condition->kind != K::Never && (!constant || !constant->value || exits);
    }
    if (auto *v = dynamic_cast<LoopStmt *>(&stmt))
    {
      loopBreaks.push_back(false);
      block(v->body);
      const bool exits = loopBreaks.back();
      loopBreaks.pop_back();
      return exits;
    }
    if (auto *v = dynamic_cast<ForInStmt *>(&stmt))
    {
      const auto iterableFlow = expression(*v->iterable);
      const auto t = v->iterable->inferredType;
      TypeRef element;
      if (t->kind == K::Never)
        element = t;
      else if (t->kind == K::List)
        element = t->elements[0];
      else if (t->kind == K::Str)
        element = valueType(K::Char);
      else if (t->kind == K::Dict)
        element = valueType(K::Tuple, t->elements);
      else
        fail(v->range, "value is not iterable");
      symbols.enterScope();
      const auto outerReachable = flowReachable;
      flowReachable = flowReachable && iterableFlow->kind != K::Never;
      std::set<std::string> names;
      pattern(*v->pattern, element, false, false, names);
      loopBreaks.push_back(false);
      block(v->body);
      loopBreaks.pop_back();
      symbols.leaveScope();
      flowReachable = outerReachable;
      return iterableFlow->kind != K::Never;
    }
    if (dynamic_cast<BreakStmt *>(&stmt) || dynamic_cast<ContinueStmt *>(&stmt))
    {
      if (loopBreaks.empty())
        fail(stmt.range, "loop control requires a loop");
      if (dynamic_cast<BreakStmt *>(&stmt) && flowReachable)
        loopBreaks.back() = true;
      return false;
    }
    fail(stmt.range, "unsupported statement");
  }

  void Analyzer::patternFields(std::vector<FieldPattern> &fields, TypeRef t, bool isMutable, bool matching,
                               std::set<std::string> &names, SourceRange range)
  {
    const auto &fieldsNames = t->kind == K::Struct ? model.definitions.at(t->name).fields : t->names;
    const auto &members = t->kind == K::Struct ? model.definitions.at(t->name).members : t->elements;
    if (fields.size() != fieldsNames.size())
      fail(range, "pattern must name every field");
    std::set<std::string> seen;
    for (auto &field : fields)
    {
      auto found = std::find(fieldsNames.begin(), fieldsNames.end(), field.field.text);
      if (found == fieldsNames.end() || !seen.insert(field.field.text).second)
        fail(field.range, "unknown or duplicate pattern field");
      const auto index = static_cast<size_t>(found - fieldsNames.begin());
      field.field.symbol = index;
      pattern(*field.binding, members[index], isMutable, matching, names);
    }
  }

  void Analyzer::pattern(Pattern &p, TypeRef t, bool isMutable, bool matching, std::set<std::string> &names)
  {
    if (auto *v = dynamic_cast<BindingPattern *>(&p))
    {
      if (!names.insert(v->name.text).second)
        fail(v->range, "duplicate name in pattern");
      declare(v->name, t, isMutable);
      return;
    }
    if (dynamic_cast<WildcardPattern *>(&p))
      return;
    if (auto *v = dynamic_cast<LiteralPattern *>(&p))
    {
      if (!matching)
        fail(v->range, "declaration requires an irrefutable pattern");
      expression(*v->literal, t);
      return;
    }
    if (auto *v = dynamic_cast<NegativePattern *>(&p))
    {
      if (!matching)
        fail(v->range, "declaration requires an irrefutable pattern");
      if (auto *n = dynamic_cast<IntegerLiteral *>(v->number.get()))
      {
        if (!integerType(t) || (t->kind == K::U32 && n->value != 0) ||
            n->value > (t->kind == K::I64 ? uint64_t{1} << 63 : uint64_t{1} << 31))
          fail(v->range, "negative pattern out of range");
        n->inferredType = t;
      }
      else
        expression(*v->number, t);
      return;
    }
    if (auto *v = dynamic_cast<TuplePattern *>(&p))
    {
      if (t->kind != K::Tuple || t->elements.size() != v->elements.size())
        fail(v->range, "tuple pattern type mismatch");
      for (size_t i = 0; i < v->elements.size(); ++i)
        pattern(*v->elements[i], t->elements[i], isMutable, matching, names);
      return;
    }
    if (auto *v = dynamic_cast<RecordPattern *>(&p))
    {
      if (t->kind != K::Record)
        fail(v->range, "record pattern type mismatch");
      patternFields(v->fields, t, isMutable, matching, names, v->range);
      return;
    }
    if (auto *v = dynamic_cast<StructPattern *>(&p))
    {
      if (t->kind != K::Struct || t->name != v->type.text)
        fail(v->range, "struct pattern type mismatch");
      patternFields(v->fields, t, isMutable, matching, names, v->range);
      return;
    }
    if (auto *v = dynamic_cast<VariantPattern *>(&p))
    {
      if (t->kind != K::Enum || t->name != v->path.owner.text)
        fail(v->range, "enum pattern type mismatch");
      const auto &definition = model.definitions.at(t->name);
      const auto found = std::find(definition.variants.begin(), definition.variants.end(), v->path.member.text);
      if (found == definition.variants.end())
        fail(v->range, "unknown enum variant");
      if (!matching && definition.variants.size() != 1)
        fail(v->range, "declaration requires a single-variant enum");
      const auto i = static_cast<size_t>(found - definition.variants.begin());
      v->path.member.symbol = i;
      pattern(*v->payload, definition.payloads[i], isMutable, matching, names);
      return;
    }
    fail(p.range, "unsupported pattern");
  }
}
