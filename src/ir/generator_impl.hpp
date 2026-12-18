#pragma once

#include "ir/generator.hpp"
#include "runtime.h"

#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace gibc::ir
{
  struct Value
  {
    ast::TypeRef type;
    std::string name;
  };
  std::string llvmType(const ast::TypeRef &type, bool result = false);
  std::string functionName(ast::SymbolId id);

  class ModuleEmitter
  {
  public:
    explicit ModuleEmitter(const semantic::Model &model) : model(model)
    {
    }
    void emit(std::ostream &out);
    std::string constant(const std::string &bytes);
    const semantic::Model &model;
    std::set<std::string> declarations;
    std::ostringstream globals;

  private:
    std::size_t nextConstant = 0;
  };

  class FunctionEmitter
  {
  public:
    FunctionEmitter(ModuleEmitter &module, const semantic::Function &function) : module(module), function(function)
    {
    }
    void emit(std::ostream &out);

  private:
    using Arguments = std::vector<std::pair<std::string, std::string>>;
    struct Loop
    {
      std::string exit, next, iterable;
    };
    std::string temp();
    std::string label();
    std::string instruction(const std::string &rhs);
    std::string runtime(const std::string &result, const std::string &name, const Arguments &arguments);
    void start(const std::string &label);
    void jump(const std::string &label);
    void branch(const std::string &condition, const std::string &yes, const std::string &no);
    void guard(const std::string &bad, int code);
    std::string slot(ast::SymbolId id, ast::TypeRef type);
    std::string scratch(ast::TypeRef type);
    Value load(const std::string &slot, ast::TypeRef type);
    void store(const std::string &slot, const Value &value);
    Value expression(const ast::Expr &expr);
    Value block(const ast::Block &block);
    void statement(const ast::Stmt &statement);
    Value binary(ast::BinaryOp op, Value left, Value right);
    Value call(const ast::CallExpr &expr);
    Value conditional(const ast::IfExpr &expr);
    Value match(const ast::MatchExpr &expr);
    Value aggregate(ast::TypeRef type, const std::vector<ast::ExprPtr> &elements);
    Value fields(ast::TypeRef type, const std::vector<ast::FieldInit> &fields, std::size_t tag = 0);
    Value element(Value value, std::size_t index, ast::TypeRef type);
    std::string box(Value value);
    Value unbox(const std::string &object, ast::TypeRef type);
    Value cast(Value value, ast::TypeRef target);
    void pattern(const ast::Pattern &pattern, Value value, const std::string &failure = {});
    void patternFields(const std::vector<ast::FieldPattern> &fields, Value value, const std::string &failure);
    void cleanup(std::size_t first);
    void rootStorage(const std::string &address, ast::TypeRef type);
    std::string rootPointer(const std::string &pointer);
    Value protect(Value value);
    void result(Value value);
    ModuleEmitter &module;
    const semantic::Function &function;
    std::ostringstream slots, body;
    std::set<ast::SymbolId> allocated;
    std::vector<Loop> loops;
    std::vector<std::string> roots;
    std::size_t nextId = 0;
    bool terminated = false;
  };
}
