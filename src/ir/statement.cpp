#include "generator_impl.hpp"

#include <stdexcept>

namespace gibc::ir
{
  std::string FunctionEmitter::slotName(ast::SymbolId id)
  {
    return "%slot." + std::to_string(id);
  }

  std::string FunctionEmitter::block(const ast::Block &block)
  {
    for (const auto &stmt : block.statements)
      statement(*stmt);
    return block.tail ? expression(*block.tail) : "zeroinitializer";
  }

  void FunctionEmitter::conditionalBranch(std::string_view condition, std::string_view trueLabel,
                                          std::string_view falseLabel)
  {
    body << "  br i1 " << condition << ", label %" << trueLabel << ", label %" << falseLabel << "\n\n";
  }

  void FunctionEmitter::whileStatement(const ast::WhileStmt &loop)
  {
    const auto id = std::to_string(nextId++);
    const auto conditionLabel = "while.cond." + id;
    const auto bodyLabel = "while.body." + id;
    const auto endLabel = "while.end." + id;

    // 首次进入和每轮结束都回到条件块，重新计算条件。
    body << "  br label %" << conditionLabel << "\n\n" << conditionLabel << ":\n";
    const auto condition = expression(*loop.condition);
    conditionalBranch(condition, bodyLabel, endLabel);

    body << bodyLabel << ":\n";
    block(loop.body);
    body << "  br label %" << conditionLabel << "\n\n" << endLabel << ":\n";
  }

  void FunctionEmitter::store(ast::SymbolId id, const ast::Expr &source)
  {
    if (source.inferredType != ast::SimpleType::I32)
      throw std::logic_error("expected an i32 value for store");
    const auto value = expression(source);
    body << "  store i32 " << value << ", ptr " << slotName(id) << '\n';
  }

  void FunctionEmitter::statement(const ast::Stmt &stmt)
  {
    if (const auto *decl = dynamic_cast<const ast::DeclStmt *>(&stmt))
    {
      const auto *binding = dynamic_cast<const ast::BindingPattern *>(decl->pattern.get());
      if (!binding)
        throw std::logic_error("expected a single binding in IR generation");
      const auto id = binding->name.symbol.value();
      slots << "  " << slotName(id) << " = alloca i32\n";
      store(id, *decl->initializer);
    }
    else if (const auto *assign = dynamic_cast<const ast::AssignStmt *>(&stmt))
    {
      const auto *target = dynamic_cast<const ast::VariableExpr *>(assign->target.get());
      if (!target || assign->op != ast::AssignOp::Assign)
        throw std::logic_error("unsupported assignment in IR generation");
      store(target->name.symbol.value(), *assign->value);
    }
    else if (const auto *loop = dynamic_cast<const ast::WhileStmt *>(&stmt))
      whileStatement(*loop);
    else if (const auto *expr = dynamic_cast<const ast::ExprStmt *>(&stmt))
      expression(*expr->expression);
    else
      throw std::logic_error("unsupported statement in IR generation");
  }
}
