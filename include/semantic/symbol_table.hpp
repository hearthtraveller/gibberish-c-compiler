#pragma once

#include "ast/types.hpp"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gibc::semantic
{
  enum class SymbolKind
  {
    Function,
    Local
  };

  struct Symbol
  {
    ast::SymbolId id;
    SourceRange declaration;
    SymbolKind kind;
    ast::SimpleType type; // 局部变量的类型或函数的返回类型。
    bool isMutable;
  };

  class SymbolTable
  {
  public:
    void enterScope();
    void leaveScope();

    // 返回当前层的新符号或同名已有符号，以及是否插入成功；仅成功时分配编号。
    // 返回的引用和查找所得指针在所属作用域退出或符号表销毁后失效。
    std::pair<const Symbol &, bool> insert(const ast::Name &name, SymbolKind kind, ast::SimpleType type,
                                           bool isMutable);
    const Symbol *lookup(const std::string &name) const;

  private:
    using Scope = std::unordered_map<std::string, Symbol>;
    std::vector<Scope> scopes{1};
    ast::SymbolId nextId = 0;
  };
}
