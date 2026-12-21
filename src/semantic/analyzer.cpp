#include "semantic/analyzer.hpp"

#include "semantic/symbol_table.hpp"
#include "utils/diagnostic.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace gibc::semantic
{
  using namespace ast;

  namespace
  {
    bool isBuiltin(const Type &type, SimpleType expected)
    {
      const auto *builtin = dynamic_cast<const BuiltinType *>(&type);
      return builtin && builtin->kind == expected;
    }

    class Analyzer
    {
    public:
      void analyze(Program &program);

    private:
      [[noreturn]] static void fail(SourceRange range, std::string_view message);
      static FnItem &entryPoint(Program &program);

      void declare(Name &name, SymbolKind kind, SimpleType type, bool isMutable);
      const Symbol &resolveVariable(VariableExpr &variable) const;
      SimpleType checkBinary(BinaryExpr &binary);
      SimpleType inferType(Expr &expr);
      SimpleType checkExpression(Expr &expr);
      void checkCondition(Expr &condition);
      void checkDeclaration(DeclStmt &decl);
      void checkAssignment(AssignStmt &assign);
      void checkStatement(Stmt &stmt);
      SimpleType checkBlock(Block &block);
      SimpleType checkIf(IfExpr &ifExpr);

      SymbolTable symbols;
    };

    void Analyzer::fail(SourceRange range, std::string_view message)
    {
      throw Diagnostic(Stage::Semantic, range.begin, message);
    }

    FnItem &Analyzer::entryPoint(Program &program)
    {
      if (program.items.empty())
        fail(program.range, "missing entry function 'main'");

      auto *fn = dynamic_cast<FnItem *>(program.items.front().get());
      if (!fn)
        fail(program.items.front()->range, "only the entry function is supported");
      if (fn->name.text != "main")
        fail(fn->name.range, "expected entry function 'main'");
      if (program.items.size() > 1)
        fail(program.items[1]->range, "only one top-level function 'main' is supported");
      if (fn->receiver)
        fail(fn->receiver->range, "'main' cannot have a receiver");
      if (!fn->params.empty())
        fail(fn->params.front().range, "'main' cannot have parameters");
      if (fn->returnType && !isBuiltin(*fn->returnType, SimpleType::Unit))
        fail(fn->returnType->range, "'main' must return ()");
      return *fn;
    }

    void Analyzer::declare(Name &name, SymbolKind kind, SimpleType type, bool isMutable)
    {
      const auto [symbol, inserted] = symbols.insert(name, kind, type, isMutable);
      if (!inserted)
      {
        const auto previous = symbol.declaration.begin;
        fail(name.range, "duplicate declaration of '" + name.text + "', first declared at " +
                           std::to_string(previous.line) + ":" + std::to_string(previous.column));
      }
      name.symbol = symbol.id;
    }

    const Symbol &Analyzer::resolveVariable(VariableExpr &variable) const
    {
      auto &name = variable.name;
      const auto *symbol = symbols.lookup(name.text);
      if (!symbol)
        fail(variable.range, "undeclared name '" + name.text + "'");
      if (symbol->kind != SymbolKind::Local)
        fail(variable.range, "'" + name.text + "' is not a local variable");
      name.symbol = symbol->id;
      return *symbol;
    }

    SimpleType Analyzer::checkBinary(BinaryExpr &binary)
    {
      switch (binary.op)
      {
      case BinaryOp::Add:
      case BinaryOp::Sub:
      case BinaryOp::Mul:
      case BinaryOp::Mod:
        if (checkExpression(*binary.left) != SimpleType::I32)
          fail(binary.left->range, "expected i32 operand");
        if (checkExpression(*binary.right) != SimpleType::I32)
          fail(binary.right->range, "expected i32 operand");
        return SimpleType::I32;
      case BinaryOp::Lt:
      case BinaryOp::Gt:
      case BinaryOp::Le:
      case BinaryOp::Ge:
      case BinaryOp::Eq:
      case BinaryOp::Ne:
        if (checkExpression(*binary.left) != SimpleType::I32)
          fail(binary.left->range, "expected i32 operand");
        if (checkExpression(*binary.right) != SimpleType::I32)
          fail(binary.right->range, "expected i32 operand");
        return SimpleType::Bool;
      default:
        fail(binary.range, "out of supported binary operators");
      }
    }

    SimpleType Analyzer::inferType(Expr &expr)
    {
      if (const auto *integer = dynamic_cast<const IntegerLiteral *>(&expr))
      {
        if (integer->value > std::numeric_limits<std::int32_t>::max())
          fail(integer->range, "integer literal out of range for i32");
        return SimpleType::I32;
      }
      if (auto *variable = dynamic_cast<VariableExpr *>(&expr))
        return resolveVariable(*variable).type;
      if (auto *block = dynamic_cast<BlockExpr *>(&expr))
        return checkBlock(block->body);
      if (auto *binary = dynamic_cast<BinaryExpr *>(&expr))
        return checkBinary(*binary);
      if (dynamic_cast<const BoolLiteral *>(&expr))
        return SimpleType::Bool;
      if (dynamic_cast<const UnitLiteral *>(&expr))
        return SimpleType::Unit;
      if (auto *ifExpr = dynamic_cast<IfExpr *>(&expr))
        return checkIf(*ifExpr);
      fail(expr.range, "unsupported expression");
    }

    SimpleType Analyzer::checkExpression(Expr &expr)
    {
      expr.inferredType = inferType(expr);
      return *expr.inferredType;
    }

    void Analyzer::checkCondition(Expr &condition)
    {
      if (checkExpression(condition) != SimpleType::Bool)
        fail(condition.range, "expected bool condition");
    }

    void Analyzer::checkDeclaration(DeclStmt &decl)
    {
      auto *binding = dynamic_cast<BindingPattern *>(decl.pattern.get());
      if (!binding)
        fail(decl.pattern->range, "expected a single binding name");
      if (decl.annotation && !isBuiltin(*decl.annotation, SimpleType::I32))
        fail(decl.annotation->range, "only i32 bindings are supported");

      // 初始化式只能引用声明前可见的名字。
      const auto type = checkExpression(*decl.initializer);
      if (type != SimpleType::I32)
        fail(decl.initializer->range, "expected i32 initializer");
      declare(binding->name, SymbolKind::Local, type, decl.kind == BindingKind::Var);
    }

    void Analyzer::checkAssignment(AssignStmt &assign)
    {
      if (assign.op != AssignOp::Assign)
        fail(assign.range, "compound assignment is not supported");
      auto *target = dynamic_cast<VariableExpr *>(assign.target.get());
      if (!target)
        fail(assign.target->range, "expected a variable as assignment target");
      const auto &symbol = resolveVariable(*target);
      if (!symbol.isMutable)
        fail(target->name.range, "cannot assign to immutable binding '" + target->name.text + "'");
      target->inferredType = symbol.type;
      if (checkExpression(*assign.value) != target->inferredType)
        fail(assign.value->range, "assignment type does not match the target");
    }

    void Analyzer::checkStatement(Stmt &stmt)
    {
      if (auto *decl = dynamic_cast<DeclStmt *>(&stmt))
        checkDeclaration(*decl);
      else if (auto *assign = dynamic_cast<AssignStmt *>(&stmt))
        checkAssignment(*assign);
      else if (auto *loop = dynamic_cast<WhileStmt *>(&stmt))
      {
        checkCondition(*loop->condition);
        checkBlock(loop->body);
      }
      else if (auto *expr = dynamic_cast<ExprStmt *>(&stmt))
      {
        const auto type = checkExpression(*expr->expression);
        if (type != SimpleType::I32 && type != SimpleType::Unit)
          fail(expr->range, "unsupported expression statement type");
      }
      else
        fail(stmt.range, "unsupported statement");
    }

    SimpleType Analyzer::checkBlock(Block &block)
    {
      symbols.enterScope();
      for (auto &statement : block.statements)
        checkStatement(*statement);
      const auto type = block.tail ? checkExpression(*block.tail) : SimpleType::Unit;
      symbols.leaveScope();
      return type;
    }

    void Analyzer::analyze(Program &program)
    {
      auto &main = entryPoint(program);
      declare(main.name, SymbolKind::Function, SimpleType::Unit, false);
      if (checkBlock(main.body) != SimpleType::Unit)
        fail(main.body.tail->range, "'main' must return ()");
    }

    SimpleType Analyzer::checkIf(IfExpr &ifExpr)
    {
      std::optional<SimpleType> resultType;
      for (auto &branch : ifExpr.branches)
      {
        checkCondition(*branch.condition);
        const auto branchType = checkBlock(branch.body);
        if (!resultType)
          resultType = branchType;
        else if (*resultType != branchType)
          fail(ifExpr.range, "mismatched types in 'if' branches");
      }
      if (ifExpr.otherwise)
      {
        if (checkBlock(*ifExpr.otherwise) != *resultType)
          fail(ifExpr.otherwise->range, "mismatched types in 'if' branches");
      }
      else if (*resultType != SimpleType::Unit)
        fail(ifExpr.range, "if without 'else' must return ()");
      return *resultType;
    }
  }

  void analyze(Program &program)
  {
    Analyzer{}.analyze(program);
  }
}
