#pragma once

#include "ast/ast.hpp"

#include <map>
#include <string>
#include <vector>

namespace gibc::semantic
{
  struct Function
  {
    ast::FnItem *syntax;
    ast::TypeRef owner;
    std::vector<ast::TypeRef> parameters;
    ast::TypeRef result;
  };

  struct Definition
  {
    ast::TypeRef type;
    std::vector<std::string> fields;
    std::vector<ast::TypeRef> members;
    std::vector<std::string> variants;
    std::vector<ast::TypeRef> payloads;
    std::size_t identity;
  };

  // 符号编号在整个模块唯一；函数表和局部符号表共享编号分配。
  struct Model
  {
    std::map<std::string, Definition> definitions;
    std::map<ast::SymbolId, Function> functions;
    std::map<std::string, ast::SymbolId> callableNames;
    ast::SymbolId entry = 0;
  };
}
