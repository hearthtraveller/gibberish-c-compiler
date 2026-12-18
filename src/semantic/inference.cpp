#include "analyzer_impl.hpp"

#include "runtime.h"

#include <algorithm>
#include <limits>

namespace gibc::semantic
{
  using namespace ast;
  using K = ValueKind;

  std::optional<std::int64_t> Analyzer::constantInteger(const Expr &expr)
  {
    using Limits = std::numeric_limits<std::int64_t>;
    std::optional<std::int64_t> value;
    if (const auto *v = dynamic_cast<const IntegerLiteral *>(&expr))
    {
      if (v->value <= static_cast<std::uint64_t>(Limits::max()))
        value = static_cast<std::int64_t>(v->value);
    }
    else if (const auto *v = dynamic_cast<const UnaryExpr *>(&expr); v && v->op == UnaryOp::Neg)
    {
      if (const auto *literal = dynamic_cast<const IntegerLiteral *>(v->operand.get()))
      {
        if (literal->value == (std::uint64_t{1} << 63))
          value = Limits::min();
        else if (literal->value <= static_cast<std::uint64_t>(Limits::max()))
          value = -static_cast<std::int64_t>(literal->value);
      }
      else if (const auto operand = constantInteger(*v->operand); operand && *operand != Limits::min())
        value = -*operand;
    }
    else if (const auto *v = dynamic_cast<const CastExpr *>(&expr))
      value = constantInteger(*v->operand);
    else if (const auto *v = dynamic_cast<const BinaryExpr *>(&expr))
    {
      const auto left = constantInteger(*v->left), right = constantInteger(*v->right);
      if (!left || !right)
        return {};
      const auto a = *left, b = *right;
      switch (v->op)
      {
      case BinaryOp::Add:
        if ((b > 0 && a > Limits::max() - b) || (b < 0 && a < Limits::min() - b))
          return {};
        value = a + b;
        break;
      case BinaryOp::Sub:
        if ((b < 0 && a > Limits::max() + b) || (b > 0 && a < Limits::min() + b))
          return {};
        value = a - b;
        break;
      case BinaryOp::Mul:
        if (a > 0 ? (b > 0 ? a > Limits::max() / b : b < Limits::min() / a)
                  : a < 0 && (b > 0 ? a < Limits::min() / b : b < 0 && a < Limits::max() / b))
          return {};
        value = a * b;
        break;
      case BinaryOp::Div:
      case BinaryOp::Mod:
        if (b == 0)
          return {};
        if (a == Limits::min() && b == -1)
        {
          if (v->op == BinaryOp::Div)
            return {};
          value = 0;
        }
        else
          value = v->op == BinaryOp::Div ? a / b : a % b;
        break;
      default:
        return {};
      }
    }
    if (!value || !expr.inferredType || !integerType(expr.inferredType))
      return {};
    if (expr.inferredType->kind == K::I32 && (*value < INT32_MIN || *value > INT32_MAX))
      return {};
    if (expr.inferredType->kind == K::U32 && (*value < 0 || static_cast<std::uint64_t>(*value) > UINT32_MAX))
      return {};
    return value;
  }

  TypeRef Analyzer::constrain(TypeRef left, TypeRef right, SourceRange range)
  {
    if (!left)
      return right;
    if (!right)
      return left->kind == K::Never ? TypeRef{} : left;
    if (left->kind == K::Never)
      return right;
    if (right->kind == K::Never)
      return left;
    if (left->kind != right->kind || left->name != right->name || left->names != right->names ||
        left->elements.size() != right->elements.size())
      fail(range, "incompatible types: " + typeName(left) + " and " + typeName(right));
    std::vector<TypeRef> members;
    for (size_t i = 0; i < left->elements.size(); ++i)
      members.push_back(constrain(left->elements[i], right->elements[i], range));
    return valueType(left->kind, std::move(members), left->names, left->name);
  }

  TypeRef Analyzer::fallback(TypeRef primary, TypeRef defaults)
  {
    if (!primary)
      return defaults;
    if (primary->kind == K::Never && defaults && defaults->kind != K::Never)
      return defaults;
    if (!defaults || primary->kind != defaults->kind || primary->names != defaults->names ||
        primary->elements.size() != defaults->elements.size())
      return primary;
    std::vector<TypeRef> members;
    for (size_t i = 0; i < primary->elements.size(); ++i)
      members.push_back(fallback(primary->elements[i], defaults->elements[i]));
    return valueType(primary->kind, std::move(members), primary->names, primary->name);
  }

  bool Analyzer::determined(const TypeRef &type)
  {
    if (!type)
      return false;
    for (const auto &member : type->elements)
      if (!determined(member))
        return false;
    return true;
  }

  void Analyzer::hintPattern(const Pattern &p, TypeRef type)
  {
    if (const auto *v = dynamic_cast<const BindingPattern *>(&p))
      hintScopes.back()[v->name.text] = type;
    else if (const auto *v = dynamic_cast<const TuplePattern *>(&p))
    {
      for (size_t i = 0; i < v->elements.size(); ++i)
        hintPattern(*v->elements[i],
                    type && type->kind == K::Tuple && i < type->elements.size() ? type->elements[i] : TypeRef{});
    }
    else
    {
      const std::vector<FieldPattern> *fields = nullptr;
      if (const auto *v = dynamic_cast<const RecordPattern *>(&p))
        fields = &v->fields;
      if (const auto *v = dynamic_cast<const StructPattern *>(&p))
        fields = &v->fields;
      if (const auto *v = dynamic_cast<const VariantPattern *>(&p))
      {
        if (type && type->kind == K::Enum)
        {
          const auto &definition = model.definitions.at(type->name);
          const auto found = std::find(definition.variants.begin(), definition.variants.end(), v->path.member.text);
          if (found != definition.variants.end())
            hintPattern(*v->payload, definition.payloads[found - definition.variants.begin()]);
        }
      }
      if (!fields)
        return;
      for (const auto &field : *fields)
      {
        TypeRef member;
        if (type && (type->kind == K::Record || type->kind == K::Struct))
        {
          const auto &names = type->kind == K::Struct ? model.definitions.at(type->name).fields : type->names;
          const auto &types = type->kind == K::Struct ? model.definitions.at(type->name).members : type->elements;
          const auto found = std::find(names.begin(), names.end(), field.field.text);
          if (found != names.end())
            member = types[found - names.begin()];
        }
        hintPattern(*field.binding, member);
      }
    }
  }

  TypeRef Analyzer::hintBlock(Block &body, bool defaults)
  {
    hintScopes.emplace_back();
    bool exits = false;
    for (auto &stmt : body.statements)
    {
      if (auto *v = dynamic_cast<DeclStmt *>(stmt.get()))
        hintPattern(*v->pattern, v->annotation ? type(*v->annotation) : hint(*v->initializer, defaults));
      else if (dynamic_cast<ReturnStmt *>(stmt.get()) || dynamic_cast<BreakStmt *>(stmt.get()) ||
               dynamic_cast<ContinueStmt *>(stmt.get()))
        exits = true;
      else if (auto *v = dynamic_cast<ExprStmt *>(stmt.get()))
      {
        const auto t = hint(*v->expression, defaults);
        exits = exits || (t && t->kind == K::Never);
      }
    }
    auto result = exits ? valueType(K::Never) : body.tail ? hint(*body.tail, defaults) : valueType(K::Unit);
    hintScopes.pop_back();
    return result;
  }

  TypeRef Analyzer::hint(Expr &expr, bool defaults)
  {
    if (auto *v = dynamic_cast<VariableExpr *>(&expr))
    {
      for (auto scope = hintScopes.rbegin(); scope != hintScopes.rend(); ++scope)
      {
        const auto found = scope->find(v->name.text);
        if (found != scope->end())
          return found->second;
      }
      const auto *symbol = symbols.lookup(v->name.text);
      return symbol ? symbol->type : TypeRef{};
    }
    if (dynamic_cast<SelfExpr *>(&expr))
      return receiverType;
    if (dynamic_cast<IntegerLiteral *>(&expr))
      return defaults ? valueType(K::I32) : TypeRef{};
    if (dynamic_cast<FloatLiteral *>(&expr))
      return valueType(K::F64);
    if (dynamic_cast<StringLiteral *>(&expr))
      return valueType(K::Str);
    if (dynamic_cast<CharLiteral *>(&expr))
      return valueType(K::Char);
    if (dynamic_cast<BoolLiteral *>(&expr))
      return valueType(K::Bool);
    if (dynamic_cast<UnitLiteral *>(&expr))
      return valueType(K::Unit);
    if (auto *v = dynamic_cast<ListExpr *>(&expr))
    {
      TypeRef element;
      for (auto &item : v->elements)
        element = constrain(element, hint(*item, false), item->range);
      if (defaults)
        for (auto &item : v->elements)
          element = fallback(element, hint(*item, true));
      return valueType(K::List, {element});
    }
    if (auto *v = dynamic_cast<DictExpr *>(&expr))
    {
      TypeRef key, value;
      for (auto &entry : v->entries)
      {
        key = constrain(key, hint(*entry.key, false), entry.range);
        value = constrain(value, hint(*entry.value, false), entry.range);
      }
      if (defaults)
        for (auto &entry : v->entries)
        {
          key = fallback(key, hint(*entry.key, true));
          value = fallback(value, hint(*entry.value, true));
        }
      return valueType(K::Dict, {key, value});
    }
    if (auto *v = dynamic_cast<TupleExpr *>(&expr))
    {
      std::vector<TypeRef> members;
      for (auto &item : v->elements)
        members.push_back(hint(*item, defaults));
      return valueType(K::Tuple, std::move(members));
    }
    if (auto *v = dynamic_cast<RecordExpr *>(&expr))
    {
      std::map<std::string, TypeRef> sorted;
      for (auto &field : v->fields)
        sorted.emplace(field.field.text, hint(*field.value, defaults));
      std::vector<std::string> names;
      std::vector<TypeRef> members;
      for (const auto &[name, member] : sorted)
      {
        names.push_back(name);
        members.push_back(member);
      }
      return valueType(K::Record, std::move(members), std::move(names));
    }
    if (auto *v = dynamic_cast<StructExpr *>(&expr))
    {
      const auto found = model.definitions.find(v->type.text);
      return found == model.definitions.end() ? TypeRef{} : found->second.type;
    }
    if (auto *v = dynamic_cast<RecordVariantExpr *>(&expr))
    {
      const auto found = model.definitions.find(v->path.owner.text);
      return found == model.definitions.end() ? TypeRef{} : found->second.type;
    }
    if (auto *v = dynamic_cast<CastExpr *>(&expr))
    {
      const auto operand = hint(*v->operand, false);
      return operand && operand->kind == K::Never ? operand : type(*v->target);
    }
    if (auto *v = dynamic_cast<UnaryExpr *>(&expr))
      return v->op == UnaryOp::Not ? valueType(K::Bool) : hint(*v->operand, defaults);
    if (auto *v = dynamic_cast<BinaryExpr *>(&expr))
    {
      const auto left = hint(*v->left, false), right = hint(*v->right, false);
      if (left && left->kind == K::Never)
        return left;
      if (right && right->kind == K::Never && v->op != BinaryOp::And && v->op != BinaryOp::Or)
        return right;
      if (v->op >= BinaryOp::Lt)
        return valueType(K::Bool);
      auto result = constrain(hint(*v->left, false), hint(*v->right, false), v->range);
      return defaults ? fallback(fallback(result, hint(*v->left)), hint(*v->right)) : result;
    }
    if (auto *v = dynamic_cast<BlockExpr *>(&expr))
      return hintBlock(v->body, defaults);
    if (auto *v = dynamic_cast<IfExpr *>(&expr))
    {
      TypeRef result;
      bool remaining = true;
      for (auto &branch : v->branches)
      {
        const auto condition = hint(*branch.condition, false);
        if (condition && condition->kind == K::Never)
        {
          remaining = false;
          break;
        }
        result = constrain(result, hintBlock(branch.body, false), branch.body.range);
      }
      if (remaining)
        result = constrain(result, v->otherwise ? hintBlock(*v->otherwise, false) : valueType(K::Unit), v->range);
      else if (!result)
        result = valueType(K::Never);
      if (defaults)
      {
        for (auto &branch : v->branches)
        {
          const auto condition = hint(*branch.condition, false);
          if (condition && condition->kind == K::Never)
            break;
          result = fallback(result, hintBlock(branch.body, true));
        }
        if (remaining && v->otherwise)
          result = fallback(result, hintBlock(*v->otherwise, true));
      }
      return result;
    }
    if (auto *v = dynamic_cast<MatchExpr *>(&expr))
    {
      auto subject = hint(*v->subject, defaults);
      if (subject && subject->kind == K::Never)
        return subject;
      TypeRef result;
      for (const bool pass : {false, true})
      {
        if (pass && !defaults)
          break;
        for (auto &arm : v->arms)
        {
          hintScopes.emplace_back();
          hintPattern(*arm.pattern, subject);
          const auto guard = arm.guard ? hint(*arm.guard, false) : TypeRef{};
          auto armType = guard && guard->kind == K::Never ? valueType(K::Never) : hint(*arm.result, pass);
          hintScopes.pop_back();
          result = pass ? fallback(result, armType) : constrain(result, armType, arm.range);
        }
      }
      return result;
    }
    if (auto *v = dynamic_cast<CallExpr *>(&expr))
    {
      for (auto &arg : v->arguments)
      {
        const auto argument = hint(*arg, false);
        if (argument && argument->kind == K::Never)
          return argument;
      }
      std::string name;
      if (auto *n = dynamic_cast<VariableExpr *>(v->callee.get()))
        name = n->name.text;
      if (auto *p = dynamic_cast<PathExpr *>(v->callee.get()))
      {
        name = p->path.owner.text + "::" + p->path.member.text;
        const auto found = model.definitions.find(p->path.owner.text);
        if (found != model.definitions.end() && found->second.type->kind == K::Enum)
          return found->second.type;
      }
      if (!name.empty())
      {
        if (name == "input")
          return valueType(K::Tuple, {valueType(K::Bool), valueType(K::Str)});
        if (name == "print" || name == "error")
          return valueType(K::Unit);
        const auto found = model.callableNames.find(name);
        if (found != model.callableNames.end())
          return model.functions.at(found->second).result;
      }
      if (auto *member = dynamic_cast<MemberExpr *>(v->callee.get()))
      {
        auto receiver = hint(*member->object, defaults);
        if (!receiver)
          return {};
        if (receiver->kind == K::Never)
          return receiver;
        if (receiver->kind == K::Struct)
        {
          const auto found = model.callableNames.find(receiver->name + "::" + member->member.text);
          return found == model.callableNames.end() ? TypeRef{} : model.functions.at(found->second).result;
        }
        return method(receiver, member->member.text, v->range).result;
      }
    }
    if (auto *v = dynamic_cast<MemberExpr *>(&expr))
    {
      auto receiver = hint(*v->object, defaults);
      if (!receiver || (receiver->kind != K::Struct && receiver->kind != K::Record))
        return {};
      const auto &names = receiver->kind == K::Struct ? model.definitions.at(receiver->name).fields : receiver->names;
      const auto &types =
        receiver->kind == K::Struct ? model.definitions.at(receiver->name).members : receiver->elements;
      const auto found = std::find(names.begin(), names.end(), v->member.text);
      return found == names.end() ? TypeRef{} : types[found - names.begin()];
    }
    if (auto *v = dynamic_cast<TupleIndexExpr *>(&expr))
    {
      auto receiver = hint(*v->object, defaults);
      return receiver && receiver->kind == K::Tuple && v->index < receiver->elements.size()
               ? receiver->elements[v->index]
               : TypeRef{};
    }
    if (auto *v = dynamic_cast<IndexExpr *>(&expr))
    {
      auto receiver = hint(*v->object, defaults);
      if (!receiver)
        return {};
      if (receiver->kind == K::Str)
        return valueType(K::Char);
      if (receiver->kind == K::Dict)
        return receiver->elements[1];
      if (receiver->kind == K::List)
        return receiver->elements[0];
    }
    if (auto *v = dynamic_cast<RangeExpr *>(&expr))
    {
      auto element = constrain(hint(*v->start, false), hint(*v->end, false), v->range);
      if (v->step)
        element = constrain(element, hint(*v->step, false), v->range);
      if (defaults)
        element = fallback(element, valueType(K::I32));
      return valueType(K::List, {element});
    }
    return {};
  }
  Analyzer::BuiltinMethod Analyzer::method(TypeRef receiver, const std::string &name, SourceRange range)
  {
    static const std::map<std::string, int> methods = {
      {"len", GIB_RT_LEN},   {"contains", GIB_RT_CONTAINS}, {"split", GIB_RT_SPLIT},   {"push", GIB_RT_PUSH},
      {"pop", GIB_RT_POP},   {"insert", GIB_RT_INSERT},     {"remove", GIB_RT_REMOVE}, {"clone", GIB_RT_CLONE},
      {"keys", GIB_RT_KEYS}, {"values", GIB_RT_VALUES},     {"to_str", GIB_RT_TO_STR}, {"sqrt", GIB_RT_SQRT},
      {"abs", GIB_RT_ABS},   {"floor", GIB_RT_FLOOR},       {"ceil", GIB_RT_CEIL},     {"pow", GIB_RT_POW}};
    const auto found = methods.find(name);
    if (found == methods.end())
      fail(range, "unknown builtin method");
    const auto id = found->second;
    std::vector<TypeRef> params;
    TypeRef result = valueType(K::Unit);
    const bool list = receiver->kind == K::List, dict = receiver->kind == K::Dict, str = receiver->kind == K::Str;
    switch (id)
    {
    case GIB_RT_LEN:
      if (!list && !dict && !str)
        fail(range, "len requires a container or string");
      result = valueType(K::I32);
      break;
    case GIB_RT_CONTAINS:
      if (!list && !dict && !str)
        fail(range, "contains requires a container or string");
      params = {str ? valueType(K::Str) : receiver->elements[0]};
      result = valueType(K::Bool);
      break;
    case GIB_RT_SPLIT:
      if (!str)
        fail(range, "split requires a string");
      params = {valueType(K::Str)};
      result = valueType(K::List, {valueType(K::Str)});
      break;
    case GIB_RT_PUSH:
      if (!list)
        fail(range, "push requires a list");
      params = {receiver->elements[0]};
      break;
    case GIB_RT_POP:
      if (!list)
        fail(range, "pop requires a list");
      result = receiver->elements[0];
      break;
    case GIB_RT_INSERT:
      if (!list)
        fail(range, "insert requires a list");
      params = {valueType(K::I32), receiver->elements[0]};
      break;
    case GIB_RT_REMOVE:
      if (!list && !dict)
        fail(range, "remove requires a container");
      params = {list ? valueType(K::I32) : receiver->elements[0]};
      if (list)
        result = receiver->elements[0];
      break;
    case GIB_RT_CLONE:
      if (!list && !dict)
        fail(range, "clone requires a container");
      result = receiver;
      break;
    case GIB_RT_KEYS:
    case GIB_RT_VALUES:
      if (!dict)
        fail(range, "keys and values require a dictionary");
      result = valueType(K::List, {receiver->elements[id == GIB_RT_KEYS ? 0 : 1]});
      break;
    case GIB_RT_TO_STR:
      result = valueType(K::Str);
      break;
    default:
      if (receiver->kind != K::F64)
        fail(range, "math method requires f64");
      if (id == GIB_RT_POW)
        params = {valueType(K::F64)};
      result = receiver;
      break;
    }
    return {id, std::move(params), result};
  }

}
