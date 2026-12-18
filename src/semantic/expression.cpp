#include "analyzer_impl.hpp"

#include <algorithm>
#include <limits>

namespace gibc::semantic
{
  using namespace ast;
  using K = ValueKind;

  TypeRef Analyzer::hint(Expr &expr, bool defaults)
  {
    if (auto *v = dynamic_cast<VariableExpr *>(&expr))
    {
      const auto *symbol = symbols.lookup(v->name.text);
      return symbol ? symbol->type : TypeRef{};
    }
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
    if (auto *v = dynamic_cast<ListExpr *>(&expr))
    {
      for (auto &item : v->elements)
        if (auto element = hint(*item, defaults))
          return valueType(K::List, {element});
    }
    if (auto *v = dynamic_cast<TupleExpr *>(&expr))
    {
      std::vector<TypeRef> types;
      for (auto &item : v->elements)
      {
        auto t = hint(*item, defaults);
        if (!t)
          return {};
        types.push_back(t);
      }
      return valueType(K::Tuple, std::move(types));
    }
    if (auto *v = dynamic_cast<CastExpr *>(&expr))
      return type(*v->target);
    if (auto *v = dynamic_cast<UnaryExpr *>(&expr))
      return v->op == UnaryOp::Not ? valueType(K::Bool) : hint(*v->operand, defaults);
    if (auto *v = dynamic_cast<BinaryExpr *>(&expr))
    {
      if (v->op >= BinaryOp::Lt)
        return valueType(K::Bool);
      if (auto t = hint(*v->left, false))
        return t;
      if (auto t = hint(*v->right, false))
        return t;
      return defaults ? hint(*v->left, true) : TypeRef{};
    }
    if (auto *v = dynamic_cast<BlockExpr *>(&expr))
      return v->body.tail ? hint(*v->body.tail, defaults) : TypeRef{};
    if (auto *v = dynamic_cast<CallExpr *>(&expr))
    {
      if (auto *name = dynamic_cast<VariableExpr *>(v->callee.get()))
      {
        auto found = model.callableNames.find(name->name.text);
        if (found != model.callableNames.end())
          return model.functions.at(found->second).result;
      }
    }
    if (auto *v = dynamic_cast<IfExpr *>(&expr))
    {
      for (auto &branch : v->branches)
        if (branch.body.tail)
          if (auto t = hint(*branch.body.tail, defaults))
            return t;
      if (v->otherwise && v->otherwise->tail)
        return hint(*v->otherwise->tail, defaults);
    }
    return {};
  }

  TypeRef Analyzer::expression(Expr &expr, TypeRef expected)
  {
    auto result = infer(expr, expected);
    auto exits = [](const ExprPtr &child)
    {
      return child && child->alwaysExits;
    };
    bool stops = false;
    if (const auto *v = dynamic_cast<const UnaryExpr *>(&expr))
      stops = exits(v->operand);
    if (const auto *v = dynamic_cast<const CastExpr *>(&expr))
      stops = exits(v->operand);
    if (const auto *v = dynamic_cast<const CallExpr *>(&expr))
      for (const auto &arg : v->arguments)
        stops = stops || exits(arg);
    if (const auto *v = dynamic_cast<const ListExpr *>(&expr))
      for (const auto &item : v->elements)
        stops = stops || exits(item);
    if (const auto *v = dynamic_cast<const TupleExpr *>(&expr))
      for (const auto &item : v->elements)
        stops = stops || exits(item);
    if (const auto *v = dynamic_cast<const RecordExpr *>(&expr))
      for (const auto &field : v->fields)
        stops = stops || exits(field.value);
    if (const auto *v = dynamic_cast<const StructExpr *>(&expr))
      for (const auto &field : v->fields)
        stops = stops || exits(field.value);
    if (const auto *v = dynamic_cast<const RecordVariantExpr *>(&expr))
      for (const auto &field : v->payload.fields)
        stops = stops || exits(field.value);
    if (const auto *v = dynamic_cast<const IndexExpr *>(&expr))
      stops = exits(v->object) || exits(v->index);
    if (const auto *v = dynamic_cast<const RangeExpr *>(&expr))
      stops = exits(v->start) || exits(v->end) || exits(v->step);
    if (const auto *v = dynamic_cast<const DictExpr *>(&expr))
      for (const auto &entry : v->entries)
        stops = stops || exits(entry.key) || exits(entry.value);
    require(stops ? valueType(K::Never) : result, expected, expr.range);
    validateKey(result, expr.range);
    expr.inferredType = result;
    expr.alwaysExits = stops || result->kind == K::Never;
    return stops ? valueType(K::Never) : result;
  }

  TypeRef Analyzer::binary(BinaryExpr &v, TypeRef expected)
  {
    if (v.op == BinaryOp::And || v.op == BinaryOp::Or)
    {
      const auto left = expression(*v.left, valueType(K::Bool));
      expression(*v.right, valueType(K::Bool));
      return left->kind == K::Never ? left : valueType(K::Bool);
    }
    const bool compare = v.op >= BinaryOp::Lt && v.op <= BinaryOp::Ne;
    auto context = compare ? TypeRef{} : expected;
    if (!context)
    {
      context = hint(*v.left, false);
      if (!context)
        context = hint(*v.right, false);
      if (!context)
        context = hint(*v.left);
    }
    const auto left = expression(*v.left, context);
    const auto right = expression(*v.right, left->kind == K::Never ? context : left);
    if (left->kind == K::Never || right->kind == K::Never)
      return valueType(K::Never);
    if (v.op == BinaryOp::Eq || v.op == BinaryOp::Ne)
      return valueType(K::Bool);
    if (compare)
    {
      if (!integerType(left) && left->kind != K::F64 && left->kind != K::Char)
        fail(v.range, "ordered comparison requires numbers or chars");
      return valueType(K::Bool);
    }
    if (v.op == BinaryOp::Add && left->kind == K::Str)
      return left;
    if (!integerType(left) && left->kind != K::F64)
      fail(v.range, "arithmetic requires numbers");
    return left;
  }

  void Analyzer::fields(std::vector<FieldInit> &values, TypeRef expected, SourceRange range)
  {
    const auto &names = expected->kind == K::Struct ? model.definitions.at(expected->name).fields : expected->names;
    const auto &types = expected->kind == K::Struct ? model.definitions.at(expected->name).members : expected->elements;
    if (values.size() != names.size())
      fail(range, "field count mismatch");
    std::set<std::string> seen;
    for (auto &field : values)
    {
      const auto found = std::find(names.begin(), names.end(), field.field.text);
      if (found == names.end() || !seen.insert(field.field.text).second)
        fail(field.range, "unknown or duplicate field");
      const auto i = static_cast<std::size_t>(found - names.begin());
      field.field.symbol = i;
      expression(*field.value, types[i]);
    }
  }

  TypeRef Analyzer::infer(Expr &expr, TypeRef expected)
  {
    if (auto *v = dynamic_cast<IntegerLiteral *>(&expr))
    {
      const auto t = expected && integerType(expected) ? expected : valueType(K::I32);
      const auto maximum = t->kind == K::I64   ? static_cast<uint64_t>(INT64_MAX)
                           : t->kind == K::U32 ? UINT32_MAX
                                               : INT32_MAX;
      if (v->value > maximum)
        fail(v->range, "integer literal out of range for " + typeName(t));
      return t;
    }
    if (dynamic_cast<FloatLiteral *>(&expr))
      return valueType(K::F64);
    if (dynamic_cast<BoolLiteral *>(&expr))
      return valueType(K::Bool);
    if (dynamic_cast<CharLiteral *>(&expr))
      return valueType(K::Char);
    if (dynamic_cast<StringLiteral *>(&expr))
      return valueType(K::Str);
    if (dynamic_cast<UnitLiteral *>(&expr))
      return valueType(K::Unit);
    if (auto *v = dynamic_cast<VariableExpr *>(&expr))
    {
      const auto t = variable(v->name);
      if (t->kind == K::Function)
        fail(v->range, "function names must be called directly");
      return t;
    }
    if (auto *v = dynamic_cast<SelfExpr *>(&expr))
    {
      if (!receiverType)
        fail(v->range, "self requires a method receiver");
      Name name{"self", v->range, {}};
      auto t = variable(name);
      v->symbol = name.symbol;
      return t;
    }
    if (auto *v = dynamic_cast<BinaryExpr *>(&expr))
      return binary(*v, expected);
    if (auto *v = dynamic_cast<UnaryExpr *>(&expr))
    {
      if (v->op == UnaryOp::Not)
      {
        expression(*v->operand, valueType(K::Bool));
        return valueType(K::Bool);
      }
      if (auto *literal = dynamic_cast<IntegerLiteral *>(v->operand.get()))
      {
        const auto t = expected && integerType(expected) ? expected : valueType(K::I32);
        const uint64_t max = t->kind == K::I64 ? uint64_t{1} << 63 : t->kind == K::U32 ? 0 : uint64_t{1} << 31;
        if (literal->value > max)
          fail(v->range, "negative integer literal out of range");
        v->operand->inferredType = t;
        return t;
      }
      const auto t = expression(*v->operand, expected);
      if (t->kind == K::Never)
        return t;
      if (!integerType(t) && t->kind != K::F64)
        fail(v->range, "invalid negation");
      return t;
    }
    if (auto *v = dynamic_cast<CastExpr *>(&expr))
    {
      const auto from = expression(*v->operand);
      const auto to = type(*v->target);
      if (from->kind == K::Never)
        return from;
      if (!sameType(from, to) && (!scalarType(from) || !scalarType(to)))
        fail(v->range, "invalid cast");
      return to;
    }
    if (auto *v = dynamic_cast<CallExpr *>(&expr))
      return call(*v);
    if (auto *v = dynamic_cast<BlockExpr *>(&expr))
      return block(v->body, expected);
    if (auto *v = dynamic_cast<IfExpr *>(&expr))
    {
      TypeRef result;
      auto context = expected ? expected : hint(expr, false);
      if (!context)
        context = hint(expr);
      for (auto &branch : v->branches)
      {
        expression(*branch.condition, valueType(K::Bool));
        result = merge(result, block(branch.body, context), branch.body.range);
      }
      const auto last = v->otherwise ? block(*v->otherwise, context) : valueType(K::Unit);
      return merge(result, last, v->range);
    }
    if (auto *v = dynamic_cast<MatchExpr *>(&expr))
    {
      const auto subject = expression(*v->subject);
      TypeRef result = valueType(K::Never);
      for (auto &arm : v->arms)
      {
        symbols.enterScope();
        std::set<std::string> names;
        pattern(*arm.pattern, subject, false, true, names);
        if (arm.guard)
          expression(*arm.guard, valueType(K::Bool));
        auto armType = expression(*arm.result, expected ? expected : result->kind == K::Never ? TypeRef{} : result);
        result = merge(result, armType, arm.range);
        symbols.leaveScope();
      }
      return result;
    }
    if (auto *v = dynamic_cast<ListExpr *>(&expr))
    {
      TypeRef element;
      if (expected && expected->kind == K::List)
        element = expected->elements[0];
      if (!element)
        for (auto &item : v->elements)
          if ((element = hint(*item, false)))
            break;
      if (!element)
        for (auto &item : v->elements)
          if ((element = hint(*item)))
            break;
      if (!element)
        fail(v->range, "cannot infer empty list element type");
      for (auto &item : v->elements)
        expression(*item, element);
      return valueType(K::List, {element});
    }
    if (auto *v = dynamic_cast<DictExpr *>(&expr))
    {
      TypeRef key, value;
      if (expected && expected->kind == K::Dict)
      {
        key = expected->elements[0];
        value = expected->elements[1];
      }
      for (auto &entry : v->entries)
      {
        key = expression(*entry.key, key);
        value = expression(*entry.value, value);
      }
      if (!key || !value)
        fail(v->range, "cannot infer empty dictionary types");
      return valueType(K::Dict, {key, value});
    }
    if (auto *v = dynamic_cast<TupleExpr *>(&expr))
    {
      if (expected && expected->kind == K::Tuple && expected->elements.size() != v->elements.size())
        fail(v->range, "tuple arity mismatch");
      std::vector<TypeRef> elements;
      for (size_t i = 0; i < v->elements.size(); ++i)
      {
        const auto context = expected && expected->kind == K::Tuple ? expected->elements[i] : TypeRef{};
        const auto member = expression(*v->elements[i], context);
        elements.push_back(member->kind == K::Never ? (context ? context : valueType(K::Unit)) : member);
      }
      return valueType(K::Tuple, std::move(elements));
    }
    if (auto *v = dynamic_cast<RecordExpr *>(&expr))
    {
      if (expected && expected->kind == K::Record)
      {
        fields(v->fields, expected, v->range);
        return expected;
      }
      std::map<std::string, TypeRef> sorted;
      for (auto &field : v->fields)
      {
        const auto member = expression(*field.value);
        if (!sorted.emplace(field.field.text, member->kind == K::Never ? valueType(K::Unit) : member).second)
          fail(field.range, "duplicate record field");
      }
      std::vector<std::string> names;
      std::vector<TypeRef> types;
      for (const auto &[name, t] : sorted)
      {
        names.push_back(name);
        types.push_back(t);
      }
      for (auto &field : v->fields)
        field.field.symbol = std::find(names.begin(), names.end(), field.field.text) - names.begin();
      return valueType(K::Record, std::move(types), std::move(names));
    }
    if (auto *v = dynamic_cast<StructExpr *>(&expr))
    {
      const auto found = model.definitions.find(v->type.text);
      if (found == model.definitions.end() || found->second.type->kind != K::Struct)
        fail(v->range, "unknown struct");
      fields(v->fields, found->second.type, v->range);
      return found->second.type;
    }
    if (auto *v = dynamic_cast<RecordVariantExpr *>(&expr))
    {
      const auto found = model.definitions.find(v->path.owner.text);
      if (found == model.definitions.end() || found->second.type->kind != K::Enum)
        fail(v->range, "unknown enum");
      const auto &definition = found->second;
      const auto variant = std::find(definition.variants.begin(), definition.variants.end(), v->path.member.text);
      if (variant == definition.variants.end())
        fail(v->range, "unknown variant");
      const auto i = static_cast<size_t>(variant - definition.variants.begin());
      v->path.member.symbol = i;
      if (definition.payloads[i]->kind != K::Record)
        fail(v->range, "expected tuple variant");
      fields(v->payload.fields, definition.payloads[i], v->range);
      v->payload.inferredType = definition.payloads[i];
      return definition.type;
    }
    if (auto *v = dynamic_cast<MemberExpr *>(&expr))
    {
      const auto object = expression(*v->object);
      if (object->kind != K::Struct && object->kind != K::Record)
        fail(v->range, "field access requires a struct or record");
      const auto &names = object->kind == K::Struct ? model.definitions.at(object->name).fields : object->names;
      const auto &types = object->kind == K::Struct ? model.definitions.at(object->name).members : object->elements;
      const auto field = std::find(names.begin(), names.end(), v->member.text);
      if (field == names.end())
        fail(v->range, "unknown field '" + v->member.text + "'");
      v->member.symbol = field - names.begin();
      return types[*v->member.symbol];
    }
    if (auto *v = dynamic_cast<TupleIndexExpr *>(&expr))
    {
      const auto object = expression(*v->object);
      if (object->kind != K::Tuple || v->index >= object->elements.size())
        fail(v->range, "invalid tuple index");
      return object->elements[v->index];
    }
    if (auto *v = dynamic_cast<IndexExpr *>(&expr))
    {
      const auto object = expression(*v->object);
      if (object->kind == K::Dict)
      {
        expression(*v->index, object->elements[0]);
        return object->elements[1];
      }
      if (object->kind != K::List && object->kind != K::Str)
        fail(v->range, "indexing requires a list, dictionary or string");
      expression(*v->index, valueType(K::I32));
      return object->kind == K::Str ? valueType(K::Char) : object->elements[0];
    }
    if (auto *v = dynamic_cast<RangeExpr *>(&expr))
    {
      const auto t = expression(*v->start, expected && expected->kind == K::List ? expected->elements[0] : TypeRef{});
      if (!integerType(t))
        fail(v->range, "range requires integers");
      expression(*v->end, t);
      if (v->step)
      {
        expression(*v->step, t);
        if (const auto *zero = dynamic_cast<IntegerLiteral *>(v->step.get()); zero && zero->value == 0)
          fail(v->step->range, "range step cannot be zero");
      }
      return valueType(K::List, {t});
    }
    fail(expr.range, "expression is not a value in this context");
  }
}
