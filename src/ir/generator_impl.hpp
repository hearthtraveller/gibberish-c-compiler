#pragma once

#include "ir/generator.hpp"

#include <set>
#include <sstream>
#include <string>
#include <string_view>

namespace gibc::ir
{
  class FunctionEmitter
  {
  public:
    void emit(const ast::FnItem &function, std::ostream &out);

  private:
    static std::string slotName(ast::SymbolId id);
    std::string block(const ast::Block &block);
    void statement(const ast::Stmt &stmt);
    void store(ast::SymbolId id, const ast::Expr &source);
    std::string expression(const ast::Expr &expr);
    std::string checkedArithmetic(const ast::BinaryExpr &binary);
    std::string comparison(const ast::BinaryExpr &binary);
    std::string ifExpression(const ast::IfExpr &ifExpr);

    // 栈槽统一放入入口块，初始化指令留在声明的执行位置。
    std::ostringstream slots;
    std::ostringstream body;
    std::set<std::string_view> overflowIntrinsics;
    std::size_t nextId = 0;
  };
}
