#include "generator_impl.hpp"

#include <stdexcept>

namespace gibc::ir
{
  using namespace ast;
  using K = ValueKind;

  Value FunctionEmitter::block(const Block &v)
  {
    for (const auto &stmt : v.statements)
    {
      if (terminated)
        break;
      statement(*stmt);
      if (stmt->alwaysExits && !terminated)
      {
        body << "  unreachable\n";
        terminated = true;
      }
    }
    if (terminated)
      return {valueType(K::Never), {}};
    return v.tail ? expression(*v.tail) : Value{valueType(K::Unit), "zeroinitializer"};
  }

  void FunctionEmitter::statement(const Stmt &stmt)
  {
    if (const auto *v = dynamic_cast<const DeclStmt *>(&stmt))
    {
      const auto value = expression(*v->initializer);
      if (!terminated)
        pattern(*v->pattern, value);
      return;
    }
    if (const auto *v = dynamic_cast<const AssignStmt *>(&stmt))
    {
      auto value = expression(*v->value);
      if (terminated)
        return;
      const auto t = v->target->inferredType;
      std::string location, object, key, field;
      if (const auto *name = dynamic_cast<const VariableExpr *>(v->target.get()))
        location = slot(*name->name.symbol, t);
      else if (const auto *self = dynamic_cast<const SelfExpr *>(v->target.get()))
        location = slot(*self->symbol, t);
      else if (const auto *index = dynamic_cast<const IndexExpr *>(v->target.get()))
      {
        object = expression(*index->object).name;
        key = box(expression(*index->index));
      }
      else if (const auto *member = dynamic_cast<const MemberExpr *>(v->target.get()))
      {
        object = expression(*member->object).name;
        field = std::to_string(*member->member.symbol);
      }
      else
        throw std::logic_error("unsupported checked assignment target");
      if (terminated)
        return;
      if (v->op != AssignOp::Assign)
      {
        const auto old =
          !location.empty()
            ? load(location, t)
            : unbox(runtime("ptr", field.empty() ? "gib_rt_get" : "gib_rt_field",
                            {{"ptr", object}, {field.empty() ? "ptr" : "i32", field.empty() ? key : field}}),
                    t);
        const auto op = v->op == AssignOp::Add   ? BinaryOp::Add
                        : v->op == AssignOp::Sub ? BinaryOp::Sub
                        : v->op == AssignOp::Mul ? BinaryOp::Mul
                        : v->op == AssignOp::Div ? BinaryOp::Div
                                                 : BinaryOp::Mod;
        value = binary(op, old, value);
      }
      if (!location.empty())
        store(location, value);
      else
      {
        const auto boxed = box(value);
        runtime("void", field.empty() ? "gib_rt_set" : "gib_rt_field_set",
                {{"ptr", object}, {field.empty() ? "ptr" : "i32", field.empty() ? key : field}, {"ptr", boxed}});
      }
      return;
    }
    if (const auto *v = dynamic_cast<const ExprStmt *>(&stmt))
    {
      expression(*v->expression);
      return;
    }
    if (const auto *v = dynamic_cast<const ReturnStmt *>(&stmt))
    {
      const auto value = v->value ? expression(*v->value) : Value{valueType(K::Unit), "zeroinitializer"};
      result(value);
      return;
    }
    if (dynamic_cast<const BreakStmt *>(&stmt))
    {
      jump(loops.back().exit);
      return;
    }
    if (dynamic_cast<const ContinueStmt *>(&stmt))
    {
      jump(loops.back().next);
      return;
    }
    if (const auto *v = dynamic_cast<const WhileStmt *>(&stmt))
    {
      const auto condition = label(), contents = label(), exit = label();
      jump(condition);
      start(condition);
      runtime("void", "gib_rt_collect", {});
      const auto test = expression(*v->condition);
      if (terminated)
        return;
      branch(test.name, contents, exit);
      start(contents);
      loops.push_back({exit, condition, {}});
      block(v->body);
      loops.pop_back();
      jump(condition);
      start(exit);
      return;
    }
    if (const auto *v = dynamic_cast<const LoopStmt *>(&stmt))
    {
      const auto contents = label(), exit = label();
      jump(contents);
      start(contents);
      runtime("void", "gib_rt_collect", {});
      loops.push_back({exit, contents, {}});
      block(v->body);
      loops.pop_back();
      jump(contents);
      start(exit);
      return;
    }
    if (const auto *v = dynamic_cast<const ForInStmt *>(&stmt))
    {
      const auto iterable = expression(*v->iterable);
      if (terminated)
        return;
      const auto condition = label(), contents = label(), advance = label(), exit = label();
      const auto i32 = valueType(K::I32);
      const auto index = scratch(i32);
      store(index, {i32, "0"});
      runtime("void", "gib_rt_iter_begin", {{"ptr", iterable.name}});
      jump(condition);
      start(condition);
      runtime("void", "gib_rt_collect", {});
      const auto i = load(index, i32);
      const auto size = runtime("i32", "gib_rt_length", {{"ptr", iterable.name}});
      branch(instruction("icmp slt i32 " + i.name + ", " + size), contents, exit);
      start(contents);
      const auto t = iterable.type->kind == K::Dict  ? valueType(K::Tuple, iterable.type->elements)
                     : iterable.type->kind == K::Str ? valueType(K::Char)
                                                     : iterable.type->elements[0];
      const auto item = unbox(runtime("ptr", "gib_rt_iter_get", {{"ptr", iterable.name}, {"i32", i.name}}), t);
      pattern(*v->pattern, item);
      loops.push_back({exit, advance, iterable.name});
      block(v->body);
      loops.pop_back();
      jump(advance);
      start(advance);
      store(index, {i32, instruction("add i32 " + i.name + ", 1")});
      jump(condition);
      start(exit);
      runtime("void", "gib_rt_iter_end", {{"ptr", iterable.name}});
      return;
    }
    throw std::logic_error("unsupported checked statement in IR generation");
  }

  Value FunctionEmitter::conditional(const IfExpr &v)
  {
    const auto t = v.inferredType;
    const auto end = label();
    const bool valued = t->kind != K::Unit && t->kind != K::Never;
    const auto saved = valued ? scratch(t) : std::string{};
    for (const auto &branchSyntax : v.branches)
    {
      const auto yes = label(), no = label();
      const auto condition = expression(*branchSyntax.condition);
      if (terminated)
        break;
      branch(condition.name, yes, no);
      start(yes);
      const auto value = block(branchSyntax.body);
      if (valued && !terminated)
        store(saved, value);
      jump(end);
      start(no);
    }
    if (v.otherwise && !terminated)
    {
      const auto value = block(*v.otherwise);
      if (valued && !terminated)
        store(saved, value);
    }
    jump(end);
    start(end);
    if (t->kind == K::Never)
    {
      body << "  unreachable\n";
      terminated = true;
      return {t, {}};
    }
    return valued ? load(saved, t) : Value{t, "zeroinitializer"};
  }

  void FunctionEmitter::patternFields(const std::vector<FieldPattern> &fields, Value value, const std::string &failure)
  {
    const auto &types =
      value.type->kind == K::Struct ? module.model.definitions.at(value.type->name).members : value.type->elements;
    for (const auto &field : fields)
    {
      const auto i = *field.field.symbol;
      pattern(*field.binding, element(value, i, types[i]), failure);
    }
  }

  void FunctionEmitter::pattern(const Pattern &p, Value v, const std::string &failure)
  {
    if (const auto *binding = dynamic_cast<const BindingPattern *>(&p))
    {
      store(slot(*binding->name.symbol, v.type), v);
      return;
    }
    if (dynamic_cast<const WildcardPattern *>(&p))
      return;
    auto test = [&](Value literal)
    {
      const auto equal = binary(BinaryOp::Eq, v, literal);
      const auto success = label();
      branch(equal.name, success, failure);
      start(success);
    };
    if (const auto *literal = dynamic_cast<const LiteralPattern *>(&p))
    {
      test(expression(*literal->literal));
      return;
    }
    if (const auto *negative = dynamic_cast<const NegativePattern *>(&p))
    {
      if (const auto *number = dynamic_cast<const IntegerLiteral *>(negative->number.get()))
        test({v.type, number->value ? "-" + std::to_string(number->value) : "0"});
      else
      {
        const auto positive = expression(*negative->number);
        test({v.type, instruction("fneg double " + positive.name)});
      }
      return;
    }
    if (const auto *tuple = dynamic_cast<const TuplePattern *>(&p))
    {
      for (size_t i = 0; i < tuple->elements.size(); ++i)
        pattern(*tuple->elements[i], element(v, i, v.type->elements[i]), failure);
      return;
    }
    if (const auto *record = dynamic_cast<const RecordPattern *>(&p))
    {
      patternFields(record->fields, v, failure);
      return;
    }
    if (const auto *structure = dynamic_cast<const StructPattern *>(&p))
    {
      patternFields(structure->fields, v, failure);
      return;
    }
    if (const auto *variant = dynamic_cast<const VariantPattern *>(&p))
    {
      const auto tag = *variant->path.member.symbol;
      if (!failure.empty())
      {
        const auto actual = runtime("i64", "gib_rt_tag", {{"ptr", v.name}});
        const auto success = label();
        branch(instruction("icmp eq i64 " + actual + ", " + std::to_string(tag)), success, failure);
        start(success);
      }
      const auto payload = module.model.definitions.at(v.type->name).payloads[tag];
      pattern(*variant->payload, unbox(v.name, payload), failure);
      return;
    }
    throw std::logic_error("unsupported checked pattern in IR generation");
  }

  Value FunctionEmitter::match(const MatchExpr &v)
  {
    const auto subject = expression(*v.subject), t = Value{v.inferredType, {}};
    if (terminated)
      return t;
    const bool valued = t.type->kind != K::Unit && t.type->kind != K::Never;
    const auto saved = valued ? scratch(t.type) : std::string{};
    const auto end = label();
    for (const auto &arm : v.arms)
    {
      const auto next = label();
      pattern(*arm.pattern, subject, next);
      if (arm.guard)
      {
        const auto guardValue = expression(*arm.guard);
        if (!terminated)
        {
          const auto success = label();
          branch(guardValue.name, success, next);
          start(success);
        }
      }
      const auto value = expression(*arm.result);
      if (valued && !terminated)
        store(saved, value);
      jump(end);
      start(next);
    }
    runtime("void", "gib_panic", {{"i32", "10"}});
    body << "  unreachable\n";
    terminated = true;
    start(end);
    if (t.type->kind == K::Never)
    {
      body << "  unreachable\n";
      terminated = true;
      return t;
    }
    return valued ? load(saved, t.type) : Value{t.type, "zeroinitializer"};
  }
}
