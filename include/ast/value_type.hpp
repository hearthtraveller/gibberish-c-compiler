#pragma once

#include <memory>
#include <string>
#include <vector>

namespace gibc::ast
{
  enum class ValueKind
  {
    I32,
    U32,
    I64,
    F64,
    Bool,
    Char,
    Str,
    Unit,
    List,
    Dict,
    Tuple,
    Record,
    Struct,
    Enum,
    Function,
    Never
  };

  struct ValueType;
  using TypeRef = std::shared_ptr<const ValueType>;

  // 结构类型保存成员；名义类型通过 name 在语义模型中查找定义，避免递归所有权。
  struct ValueType
  {
    ValueKind kind;
    std::vector<TypeRef> elements;
    std::vector<std::string> names;
    std::string name;
  };

  TypeRef valueType(ValueKind kind, std::vector<TypeRef> elements = {}, std::vector<std::string> names = {},
                    std::string name = {});
  bool sameType(const TypeRef &left, const TypeRef &right);
  bool integerType(const TypeRef &type);
  bool scalarType(const TypeRef &type);
  std::string typeName(const TypeRef &type);
}
