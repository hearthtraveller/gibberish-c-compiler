#include "generator_impl.hpp"

#include <cstring>
#include <iomanip>
#include <limits>
#include <stdexcept>

namespace gibc::ir
{
  using namespace ast;
  using K = ValueKind;

  std::string FunctionEmitter::box(Value v)
  {
    if (terminated)
      return "null";
    const auto kind = v.type->kind;
    if (kind == K::F64)
      return runtime("ptr", "gib_rt_float", {{"double", v.name}});
    if (scalarType(v.type) || kind == K::Unit)
    {
      std::string number = kind == K::Unit ? "0" : v.name;
      if (kind != K::I64 && kind != K::Unit)
        number =
          instruction(std::string(kind == K::I32 ? "sext " : "zext ") + llvmType(v.type) + " " + number + " to i64");
      return runtime("ptr", "gib_rt_integer", {{"i64", number}, {"i32", std::to_string(static_cast<int>(kind))}});
    }
    if (kind == K::Tuple || kind == K::Record)
    {
      const auto object = runtime("ptr", "gib_rt_object",
                                  {{"i32", std::to_string(static_cast<int>(kind))},
                                   {"i64", "0"},
                                   {"i32", std::to_string(v.type->elements.size())}});
      for (size_t i = 0; i < v.type->elements.size(); ++i)
      {
        const auto field = box(element(v, i, v.type->elements[i]));
        runtime("void", "gib_rt_field_set", {{"ptr", object}, {"i32", std::to_string(i)}, {"ptr", field}});
      }
      return object;
    }
    return v.name;
  }

  Value FunctionEmitter::unbox(const std::string &object, TypeRef t)
  {
    if (terminated)
      return {t, "poison"};
    if (t->kind == K::Unit)
      return {t, "zeroinitializer"};
    if (t->kind == K::F64)
      return {t, runtime("double", "gib_rt_unfloat", {{"ptr", object}})};
    if (scalarType(t))
    {
      auto name = runtime("i64", "gib_rt_uninteger", {{"ptr", object}});
      if (t->kind != K::I64)
        name = instruction("trunc i64 " + name + " to " + llvmType(t));
      return {t, name};
    }
    if (t->kind == K::Tuple || t->kind == K::Record)
    {
      Value result{t, "zeroinitializer"};
      for (size_t i = 0; i < t->elements.size(); ++i)
      {
        const auto field =
          unbox(runtime("ptr", "gib_rt_field", {{"ptr", object}, {"i32", std::to_string(i)}}), t->elements[i]);
        result.name = instruction("insertvalue " + llvmType(t) + " " + result.name + ", " + llvmType(field.type) + " " +
                                  field.name + ", " + std::to_string(i));
      }
      return result;
    }
    return {t, object};
  }

  Value FunctionEmitter::element(Value v, size_t index, TypeRef t)
  {
    if (terminated)
      return {t, "poison"};
    if (v.type->kind == K::Tuple || v.type->kind == K::Record)
      return {t, instruction("extractvalue " + llvmType(v.type) + " " + v.name + ", " + std::to_string(index))};
    return unbox(runtime("ptr", "gib_rt_field", {{"ptr", v.name}, {"i32", std::to_string(index)}}), t);
  }

  Value FunctionEmitter::cast(Value v, TypeRef target)
  {
    if (terminated)
      return {target, "poison"};
    if (sameType(v.type, target))
      return {target, v.name};
    const auto object = box(v);
    return unbox(
      runtime("ptr", "gib_rt_cast", {{"ptr", object}, {"i32", std::to_string(static_cast<int>(target->kind))}}),
      target);
  }

  Value FunctionEmitter::aggregate(TypeRef t, const std::vector<ExprPtr> &elements)
  {
    Value result{t, "zeroinitializer"};
    if (t->kind == K::List)
    {
      result.name = runtime("ptr", "gib_rt_object", {{"i32", std::to_string(GIB_RT_LIST)}, {"i64", "0"}, {"i32", "0"}});
      for (const auto &item : elements)
      {
        const auto value = box(expression(*item));
        runtime("ptr", "gib_rt_method",
                {{"ptr", result.name}, {"i32", std::to_string(GIB_RT_PUSH)}, {"ptr", value}, {"ptr", "null"}});
      }
    }
    else
      for (size_t i = 0; i < elements.size(); ++i)
      {
        const auto value = expression(*elements[i]);
        result.name = instruction("insertvalue " + llvmType(t) + " " + result.name + ", " + llvmType(value.type) + " " +
                                  value.name + ", " + std::to_string(i));
      }
    return result;
  }

  Value FunctionEmitter::fields(TypeRef t, const std::vector<FieldInit> &fields, size_t tag)
  {
    Value result{t, "zeroinitializer"};
    if (t->kind == K::Struct || t->kind == K::Enum)
    {
      const auto identity = t->kind == K::Struct ? module.model.definitions.at(t->name).identity : tag;
      result.name = runtime("ptr", "gib_rt_object",
                            {{"i32", std::to_string(static_cast<int>(t->kind))},
                             {"i64", std::to_string(identity)},
                             {"i32", std::to_string(fields.size())}});
    }
    for (const auto &field : fields)
    {
      const auto value = expression(*field.value);
      const auto i = std::to_string(*field.field.symbol);
      if (t->kind == K::Record)
        result.name = instruction("insertvalue " + llvmType(t) + " " + result.name + ", " + llvmType(value.type) + " " +
                                  value.name + ", " + i);
      else
      {
        const auto boxed = box(value);
        runtime("void", "gib_rt_field_set", {{"ptr", result.name}, {"i32", i}, {"ptr", boxed}});
      }
    }
    return result;
  }

  Value FunctionEmitter::binary(BinaryOp op, Value left, Value right)
  {
    if (terminated)
      return {valueType(K::Never), "poison"};
    const auto t = left.type;
    const auto lt = llvmType(t);
    const bool fp = t->kind == K::F64;
    if (op == BinaryOp::Eq || op == BinaryOp::Ne)
    {
      std::string value;
      if (scalarType(t))
        value = instruction(std::string(fp ? "fcmp " : "icmp ") +
                            (op == BinaryOp::Eq ? (fp ? "oeq " : "eq ") : (fp ? "une " : "ne ")) + lt + " " +
                            left.name + ", " + right.name);
      else
      {
        auto a = box(left), b = box(right);
        const auto equal = runtime("i8", "gib_rt_equal", {{"ptr", a}, {"ptr", b}});
        value = instruction(std::string("icmp ") + (op == BinaryOp::Eq ? "ne" : "eq") + " i8 " + equal + ", 0");
      }
      return {valueType(K::Bool), value};
    }
    if (op >= BinaryOp::Lt && op <= BinaryOp::Ge)
    {
      const std::string predicate = op == BinaryOp::Lt   ? "lt"
                                    : op == BinaryOp::Le ? "le"
                                    : op == BinaryOp::Gt ? "gt"
                                                         : "ge";
      return {valueType(K::Bool), instruction(std::string(fp                                        ? "fcmp o"
                                                          : t->kind == K::U32 || t->kind == K::Char ? "icmp u"
                                                                                                    : "icmp s") +
                                              predicate + " " + lt + " " + left.name + ", " + right.name)};
    }
    if (t->kind == K::Str)
      return {t, runtime("ptr", "gib_rt_concat", {{"ptr", left.name}, {"ptr", right.name}})};
    if (fp)
    {
      const std::string opcode = op == BinaryOp::Add   ? "fadd"
                                 : op == BinaryOp::Sub ? "fsub"
                                 : op == BinaryOp::Mul ? "fmul"
                                 : op == BinaryOp::Div ? "fdiv"
                                                       : "frem";
      return {t, instruction(opcode + " double " + left.name + ", " + right.name)};
    }
    if (op == BinaryOp::Div || op == BinaryOp::Mod)
    {
      guard(instruction("icmp eq " + lt + " " + right.name + ", 0"), 2);
      if (t->kind != K::U32)
      {
        const auto minimum = t->kind == K::I64 ? "-9223372036854775808" : "-2147483648";
        const auto a = instruction("icmp eq " + lt + " " + left.name + ", " + minimum);
        const auto b = instruction("icmp eq " + lt + " " + right.name + ", -1");
        const auto overflow = instruction("and i1 " + a + ", " + b);
        if (op == BinaryOp::Div)
          guard(overflow, 1);
        else
        {
          const auto zero = label(), normal = label(), end = label();
          const auto saved = scratch(t);
          branch(overflow, zero, normal);
          start(zero);
          store(saved, {t, "0"});
          jump(end);
          start(normal);
          store(saved, {t, instruction("srem " + lt + " " + left.name + ", " + right.name)});
          jump(end);
          start(end);
          return load(saved, t);
        }
      }
      const auto opcode = std::string(t->kind == K::U32 ? "u" : "s") + (op == BinaryOp::Div ? "div" : "rem");
      return {t, instruction(opcode + " " + lt + " " + left.name + ", " + right.name)};
    }
    const auto opcode = std::string(t->kind == K::U32 ? "u" : "s") + (op == BinaryOp::Add   ? "add"
                                                                      : op == BinaryOp::Sub ? "sub"
                                                                                            : "mul");
    const auto intrinsic = "llvm." + opcode + ".with.overflow." + lt;
    const auto pairType = "{ " + lt + ", i1 }";
    const auto pair = runtime(pairType, intrinsic, {{lt, left.name}, {lt, right.name}});
    const auto value = instruction("extractvalue " + pairType + " " + pair + ", 0");
    guard(instruction("extractvalue " + pairType + " " + pair + ", 1"), 1);
    return {t, value};
  }

  Value FunctionEmitter::call(const CallExpr &v)
  {
    const auto t = v.inferredType;
    if (v.resolvedKind == CallExpr::Kind::Input)
    {
      const auto prompt = v.arguments.empty() ? "null" : expression(*v.arguments[0]).name;
      return unbox(runtime("ptr", "gib_rt_input", {{"ptr", prompt}}), t);
    }
    if (v.resolvedKind == CallExpr::Kind::Output)
    {
      const auto format = expression(*v.arguments[0]);
      const auto args =
        runtime("ptr", "gib_rt_object",
                {{"i32", std::to_string(GIB_RT_LIST)}, {"i64", "0"}, {"i32", std::to_string(v.arguments.size() - 1)}});
      for (size_t i = 1; i < v.arguments.size(); ++i)
      {
        const auto value = box(expression(*v.arguments[i]));
        runtime("void", "gib_rt_field_set", {{"ptr", args}, {"i32", std::to_string(i - 1)}, {"ptr", value}});
      }
      runtime("void", "gib_rt_print", {{"ptr", format.name}, {"ptr", args}, {"i8", std::to_string(v.resolvedTarget)}});
      return {t, "zeroinitializer"};
    }
    if (v.resolvedKind == CallExpr::Kind::Builtin)
    {
      const auto &member = dynamic_cast<const MemberExpr &>(*v.callee);
      const auto receiver = box(expression(*member.object));
      const auto first = v.arguments.empty() ? "null" : box(expression(*v.arguments[0]));
      const auto second = v.arguments.size() < 2 ? "null" : box(expression(*v.arguments[1]));
      return unbox(
        runtime("ptr", "gib_rt_method",
                {{"ptr", receiver}, {"i32", std::to_string(v.resolvedTarget)}, {"ptr", first}, {"ptr", second}}),
        t);
    }
    if (v.resolvedKind == CallExpr::Kind::Variant)
    {
      const auto object = runtime("ptr", "gib_rt_object",
                                  {{"i32", std::to_string(GIB_RT_ENUM)},
                                   {"i64", std::to_string(v.resolvedTarget)},
                                   {"i32", std::to_string(v.arguments.size())}});
      for (size_t i = 0; i < v.arguments.size(); ++i)
      {
        const auto value = box(expression(*v.arguments[i]));
        runtime("void", "gib_rt_field_set", {{"ptr", object}, {"i32", std::to_string(i)}, {"ptr", value}});
      }
      return {t, object};
    }
    std::vector<Value> args;
    if (v.resolvedKind == CallExpr::Kind::Method)
      args.push_back(expression(*dynamic_cast<const MemberExpr &>(*v.callee).object));
    for (const auto &arg : v.arguments)
      args.push_back(expression(*arg));
    if (terminated)
      return {t, "poison"};
    std::string code = "call " + llvmType(t, true) + " " + functionName(v.resolvedTarget) + "(";
    for (size_t i = 0; i < args.size(); ++i)
    {
      if (i)
        code += ", ";
      code += llvmType(args[i].type) + " " + args[i].name;
    }
    code += ')';
    runtime("void", "gib_rt_collect", {});
    if (t->kind == K::Unit)
    {
      body << "  " << code << '\n';
      return {t, "zeroinitializer"};
    }
    return protect({t, instruction(code)});
  }

  Value FunctionEmitter::expression(const Expr &expr)
  {
    const auto t = expr.inferredType;
    if (terminated)
      return {valueType(K::Never), {}};
    if (const auto *v = dynamic_cast<const IntegerLiteral *>(&expr))
      return {t, std::to_string(v->value)};
    if (const auto *v = dynamic_cast<const FloatLiteral *>(&expr))
    {
      uint64_t bits;
      std::memcpy(&bits, &v->value, sizeof bits);
      std::ostringstream literal;
      literal << "0x" << std::uppercase << std::hex << std::setw(16) << std::setfill('0') << bits;
      return {t, literal.str()};
    }
    if (const auto *v = dynamic_cast<const BoolLiteral *>(&expr))
      return {t, v->value ? "true" : "false"};
    if (const auto *v = dynamic_cast<const CharLiteral *>(&expr))
      return {t, std::to_string(v->value)};
    if (const auto *v = dynamic_cast<const StringLiteral *>(&expr))
      return {t, runtime("ptr", "gib_rt_string",
                         {{"ptr", module.constant(v->value)}, {"i64", std::to_string(v->value.size())}})};
    if (dynamic_cast<const UnitLiteral *>(&expr))
      return {t, "zeroinitializer"};
    if (const auto *v = dynamic_cast<const VariableExpr *>(&expr))
      return load(slot(*v->name.symbol, t), t);
    if (const auto *v = dynamic_cast<const SelfExpr *>(&expr))
      return load(slot(*v->symbol, t), t);
    if (const auto *v = dynamic_cast<const UnaryExpr *>(&expr))
    {
      if (v->op == UnaryOp::Neg)
      {
        if (const auto *number = dynamic_cast<const IntegerLiteral *>(v->operand.get()))
          return {t, number->value == 0 ? "0" : "-" + std::to_string(number->value)};
        const auto value = expression(*v->operand);
        if (t->kind == K::F64)
          return {t, instruction("fneg double " + value.name)};
        return binary(BinaryOp::Sub, {t, "0"}, value);
      }
      const auto value = expression(*v->operand);
      return {t, instruction("xor i1 " + value.name + ", true")};
    }
    if (const auto *v = dynamic_cast<const BinaryExpr *>(&expr))
    {
      auto left = expression(*v->left);
      if (terminated)
        return {t, "poison"};
      if (v->op == BinaryOp::And || v->op == BinaryOp::Or)
      {
        const auto saved = scratch(t), rhs = label(), end = label();
        store(saved, left);
        branch(left.name, v->op == BinaryOp::And ? rhs : end, v->op == BinaryOp::And ? end : rhs);
        start(rhs);
        const auto right = expression(*v->right);
        store(saved, right);
        jump(end);
        start(end);
        return load(saved, t);
      }
      auto right = expression(*v->right);
      return binary(v->op, left, right);
    }
    if (const auto *v = dynamic_cast<const CastExpr *>(&expr))
      return cast(expression(*v->operand), t);
    if (const auto *v = dynamic_cast<const CallExpr *>(&expr))
      return call(*v);
    if (const auto *v = dynamic_cast<const BlockExpr *>(&expr))
      return block(v->body);
    if (const auto *v = dynamic_cast<const IfExpr *>(&expr))
      return conditional(*v);
    if (const auto *v = dynamic_cast<const MatchExpr *>(&expr))
      return match(*v);
    if (const auto *v = dynamic_cast<const ListExpr *>(&expr))
      return aggregate(t, v->elements);
    if (const auto *v = dynamic_cast<const TupleExpr *>(&expr))
      return aggregate(t, v->elements);
    if (const auto *v = dynamic_cast<const RecordExpr *>(&expr))
      return fields(t, v->fields);
    if (const auto *v = dynamic_cast<const StructExpr *>(&expr))
      return fields(t, v->fields);
    if (const auto *v = dynamic_cast<const RecordVariantExpr *>(&expr))
      return fields(t, v->payload.fields, *v->path.member.symbol);
    if (const auto *v = dynamic_cast<const MemberExpr *>(&expr))
      return element(expression(*v->object), *v->member.symbol, t);
    if (const auto *v = dynamic_cast<const TupleIndexExpr *>(&expr))
      return element(expression(*v->object), v->index, t);
    if (const auto *v = dynamic_cast<const IndexExpr *>(&expr))
    {
      const auto object = expression(*v->object);
      const auto key = box(expression(*v->index));
      return unbox(runtime("ptr", "gib_rt_get", {{"ptr", object.name}, {"ptr", key}}), t);
    }
    if (const auto *v = dynamic_cast<const DictExpr *>(&expr))
    {
      const auto object =
        runtime("ptr", "gib_rt_object", {{"i32", std::to_string(GIB_RT_DICT)}, {"i64", "0"}, {"i32", "0"}});
      for (const auto &entry : v->entries)
      {
        const auto key = box(expression(*entry.key)), value = box(expression(*entry.value));
        runtime("void", "gib_rt_set", {{"ptr", object}, {"ptr", key}, {"ptr", value}});
      }
      return {t, object};
    }
    if (const auto *v = dynamic_cast<const RangeExpr *>(&expr))
    {
      const auto from = expression(*v->start), to = expression(*v->end);
      const auto step = v->step ? expression(*v->step) : Value{from.type, "1"};
      if (terminated)
        return {t, "poison"};
      auto wide = [&](const Value &value)
      {
        if (value.type->kind == K::I64)
          return value.name;
        return instruction(std::string(value.type->kind == K::U32 ? "zext" : "sext") + " i32 " + value.name +
                           " to i64");
      };
      const auto a = wide(from), b = wide(to), c = wide(step);
      return {t, runtime("ptr", "gib_rt_range",
                         {{"i64", a},
                          {"i64", b},
                          {"i64", c},
                          {"i32", std::to_string(static_cast<int>(from.type->kind))},
                          {"i8", v->inclusive ? "1" : "0"}})};
    }
    throw std::logic_error("unsupported checked expression in IR generation");
  }
}
