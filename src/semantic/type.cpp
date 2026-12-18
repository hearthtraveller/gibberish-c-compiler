#include "ast/value_type.hpp"

#include <utility>

namespace gibc::ast
{
  TypeRef valueType(ValueKind kind, std::vector<TypeRef> elements, std::vector<std::string> names, std::string name)
  {
    return std::make_shared<ValueType>(ValueType{kind, std::move(elements), std::move(names), std::move(name)});
  }

  bool sameType(const TypeRef &left, const TypeRef &right)
  {
    if (!left || !right)
      return !left && !right;
    if (left->kind != right->kind || left->name != right->name || left->names != right->names ||
        left->elements.size() != right->elements.size())
      return false;
    for (std::size_t i = 0; i < left->elements.size(); ++i)
      if (!sameType(left->elements[i], right->elements[i]))
        return false;
    return true;
  }

  bool integerType(const TypeRef &type)
  {
    return type && (type->kind == ValueKind::I32 || type->kind == ValueKind::U32 || type->kind == ValueKind::I64);
  }

  bool scalarType(const TypeRef &type)
  {
    return type && (integerType(type) || type->kind == ValueKind::F64 || type->kind == ValueKind::Bool ||
                    type->kind == ValueKind::Char);
  }

  std::string typeName(const TypeRef &type)
  {
    if (!type)
      return "unknown";
    if (!type->name.empty())
      return type->name;
    static const char *names[] = {"i32",  "u32",  "i64",   "f64",    "bool",   "char", "str",      "()",
                                  "list", "dict", "tuple", "record", "struct", "enum", "function", "never"};
    std::string result = names[static_cast<int>(type->kind)];
    if (!type->elements.empty())
    {
      result += '<';
      for (std::size_t i = 0; i < type->elements.size(); ++i)
      {
        if (i)
          result += ", ";
        if (!type->names.empty())
          result += type->names[i] + ": ";
        result += typeName(type->elements[i]);
      }
      result += '>';
    }
    return result;
  }
}
