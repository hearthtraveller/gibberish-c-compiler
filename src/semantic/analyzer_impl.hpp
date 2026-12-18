#pragma once

#include "semantic/analyzer.hpp"
#include "semantic/symbol_table.hpp"
#include "utils/diagnostic.hpp"

#include <set>
#include <cstdint>
#include <optional>
#include <unordered_map>

namespace gibc::semantic
{
  class Analyzer
  {
  public:
    Model analyze(ast::Program &program);

  private:
    [[noreturn]] static void fail(SourceRange range, const std::string &message);
    static void require(const ast::TypeRef &actual, const ast::TypeRef &expected, SourceRange range);
    ast::TypeRef type(const ast::Type &syntax);
    bool keyType(const ast::TypeRef &type, std::set<std::string> &visited) const;
    void validateKey(const ast::TypeRef &type, SourceRange range) const;
    void declare(ast::Name &name, ast::TypeRef type, bool isMutable, SymbolKind kind = SymbolKind::Local);
    ast::TypeRef variable(ast::Name &name, bool writing = false);
    ast::TypeRef hint(ast::Expr &expr, bool defaults = true);
    struct Flow
    {
      bool normal = true;
      bool breaks = false;
      bool continues = false;
    };
    static Flow sequence(Flow first, Flow second);
    Flow preview(const ast::Expr &expr);
    Flow preview(const ast::Stmt &stmt);
    Flow preview(const ast::Block &block);
    ast::TypeRef hintBlock(ast::Block &body, bool defaults);
    void hintPattern(const ast::Pattern &pattern, ast::TypeRef type);
    static ast::TypeRef constrain(ast::TypeRef left, ast::TypeRef right, SourceRange range);
    static ast::TypeRef fallback(ast::TypeRef primary, ast::TypeRef defaults);
    static bool determined(const ast::TypeRef &type);
    static std::optional<std::int64_t> constantInteger(const ast::Expr &expr);
    struct BuiltinMethod
    {
      int id;
      std::vector<ast::TypeRef> parameters;
      ast::TypeRef result;
    };
    BuiltinMethod method(ast::TypeRef receiver, const std::string &name, SourceRange range);
    ast::TypeRef expression(ast::Expr &expr, ast::TypeRef expected = {});
    ast::TypeRef infer(ast::Expr &expr, ast::TypeRef expected);
    ast::TypeRef binary(ast::BinaryExpr &expr, ast::TypeRef expected);
    ast::TypeRef call(ast::CallExpr &expr);
    ast::TypeRef block(ast::Block &body, ast::TypeRef expected = {});
    bool statement(ast::Stmt &stmt);
    ast::TypeRef target(ast::Expr &expr);
    void pattern(ast::Pattern &pattern, ast::TypeRef type, bool isMutable, bool matching, std::set<std::string> &names);
    ast::TypeRef fields(std::vector<ast::FieldInit> &fields, ast::TypeRef expected, SourceRange range);
    void patternFields(std::vector<ast::FieldPattern> &fields, ast::TypeRef expected, bool isMutable, bool matching,
                       std::set<std::string> &names, SourceRange range);
    ast::TypeRef recordType(const std::vector<ast::Field> &fields);
    void registerFunction(ast::FnItem &function, ast::TypeRef owner = {});
    void checkFunction(Function &function);
    ast::TypeRef merge(ast::TypeRef left, ast::TypeRef right, SourceRange range);

    Model model;
    SymbolTable symbols;
    ast::TypeRef returnType;
    ast::TypeRef receiverType;
    std::vector<bool> loopBreaks;
    bool flowReachable = true;
    std::vector<std::map<std::string, ast::TypeRef>> hintScopes;
    std::unordered_map<const ast::Node *, Flow> previewFlows;
  };
}
