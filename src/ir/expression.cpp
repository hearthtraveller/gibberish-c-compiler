#include "generator_impl.hpp"

#include <stdexcept>

namespace gibc::ir
{
  namespace
  {
    std::string_view overflowIntrinsic(ast::BinaryOp op)
    {
      switch (op)
      {
      case ast::BinaryOp::Add:
        return "@llvm.sadd.with.overflow.i32";
      case ast::BinaryOp::Sub:
        return "@llvm.ssub.with.overflow.i32";
      case ast::BinaryOp::Mul:
        return "@llvm.smul.with.overflow.i32";
      default:
        throw std::logic_error("unsupported binary operator in IR generation");
      }
    }
  }

  std::string FunctionEmitter::expression(const ast::Expr &expr)
  {
    if (const auto *nested = dynamic_cast<const ast::BlockExpr *>(&expr))
    {
      if (expr.inferredType != ast::SimpleType::Unit && expr.inferredType != ast::SimpleType::I32)
        throw std::logic_error("unsupported block type in IR generation");
      return block(nested->body);
    }
    if (expr.inferredType == ast::SimpleType::Unit && dynamic_cast<const ast::UnitLiteral *>(&expr))
      return "zeroinitializer";
    if (expr.inferredType != ast::SimpleType::I32)
      throw std::logic_error("expected an i32 expression in IR generation");
    if (const auto *literal = dynamic_cast<const ast::IntegerLiteral *>(&expr))
      return std::to_string(literal->value);
    if (const auto *variable = dynamic_cast<const ast::VariableExpr *>(&expr))
    {
      const auto value = "%v." + std::to_string(nextId++);
      body << "  " << value << " = load i32, ptr " << slotName(variable->name.symbol.value()) << '\n';
      return value;
    }
    if (const auto *binary = dynamic_cast<const ast::BinaryExpr *>(&expr))
      return checkedArithmetic(*binary);
    throw std::logic_error("unsupported expression in IR generation");
  }

  std::string FunctionEmitter::checkedArithmetic(const ast::BinaryExpr &binary)
  {
    const auto left = expression(*binary.left);
    const auto right = expression(*binary.right);
    const auto intrinsic = overflowIntrinsic(binary.op);
    overflowIntrinsics.insert(intrinsic);

    const auto id = std::to_string(nextId++);
    const auto value = "%v." + id;
    body << "  %pair." << id << " = call { i32, i1 } " << intrinsic << "(i32 " << left << ", i32 " << right << ")\n"
         << "  " << value << " = extractvalue { i32, i1 } %pair." << id << ", 0\n"
         << "  %overflow." << id << " = extractvalue { i32, i1 } %pair." << id << ", 1\n"
         << "  br i1 %overflow." << id << ", label %panic.overflow, label %ok." << id << "\n\n"
         << "ok." << id << ":\n";
    return value;
  }
}
