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
    if (const auto *conditional = dynamic_cast<const ast::IfExpr *>(&expr))
      return ifExpression(*conditional);
    if (const auto *nested = dynamic_cast<const ast::BlockExpr *>(&expr))
    {
      if (expr.inferredType != ast::SimpleType::Unit && expr.inferredType != ast::SimpleType::I32 &&
          expr.inferredType != ast::SimpleType::Bool)
        throw std::logic_error("unsupported block type in IR generation");
      return block(nested->body);
    }
    if (expr.inferredType == ast::SimpleType::Unit && dynamic_cast<const ast::UnitLiteral *>(&expr))
      return "zeroinitializer";
    if (expr.inferredType == ast::SimpleType::Bool)
    {
      if (const auto *binary = dynamic_cast<const ast::BinaryExpr *>(&expr))
        return comparison(*binary);
      if (const auto *literal = dynamic_cast<const ast::BoolLiteral *>(&expr))
        return literal->value ? "true" : "false";
      throw std::logic_error("unsupported boolean expression in IR generation");
    }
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
    {
      if (binary->op == ast::BinaryOp::Mod)
        return checkedRemainder(*binary);
      return checkedArithmetic(*binary);
    }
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
         << "  %overflow." << id << " = extractvalue { i32, i1 } %pair." << id << ", 1\n";
    conditionalBranch("%overflow." + id, "panic.overflow", "ok." + id);
    body << "ok." << id << ":\n";
    return value;
  }

  std::string FunctionEmitter::checkedRemainder(const ast::BinaryExpr &binary)
  {
    const auto left = expression(*binary.left);
    auto divisor = expression(*binary.right);
    const auto id = std::to_string(nextId++);
    const auto *literal = dynamic_cast<const ast::IntegerLiteral *>(binary.right.get());
    if (!literal || literal->value == 0)
    {
      needsZeroDivisorPanic = true;
      const auto isZero = "%rem.zero." + id;
      const auto okLabel = "rem.ok." + id;
      body << "  " << isZero << " = icmp eq i32 " << divisor << ", 0\n";
      conditionalBranch(isZero, "panic.divzero", okLabel);
      body << okLabel << ":\n";

      // 除数为 -1 和 1 时余数都为 0，用 1 避开 INT_MIN % -1 的溢出。
      body << "  %rem.negone." << id << " = icmp eq i32 " << divisor << ", -1\n"
           << "  %rem.divisor." << id << " = select i1 %rem.negone." << id << ", i32 1, i32 " << divisor << '\n';
      divisor = "%rem.divisor." + id;
    }
    const auto value = "%v." + id;
    body << "  " << value << " = srem i32 " << left << ", " << divisor << '\n';
    return value;
  }

  std::string FunctionEmitter::comparison(const ast::BinaryExpr &binary)
  {
    const auto left = expression(*binary.left);
    const auto right = expression(*binary.right);

    std::string predicate;
    switch (binary.op)
    {
    case ast::BinaryOp::Lt:
      predicate = "slt";
      break;
    case ast::BinaryOp::Le:
      predicate = "sle";
      break;
    case ast::BinaryOp::Gt:
      predicate = "sgt";
      break;
    case ast::BinaryOp::Ge:
      predicate = "sge";
      break;
    case ast::BinaryOp::Eq:
      predicate = "eq";
      break;
    case ast::BinaryOp::Ne:
      predicate = "ne";
      break;
    default:
      throw std::logic_error("unsupported comparison operator in IR generation");
    }

    const auto value = "%v." + std::to_string(nextId++);
    body << "  " << value << " = icmp " << predicate << " i32 " << left << ", " << right << '\n';
    return value;
  }

  std::string FunctionEmitter::ifExpression(const ast::IfExpr &ifExpr)
  {
    const auto id = std::to_string(nextId++);
    const auto endLabel = "if.end." + id;
    const auto elseLabel = ifExpr.otherwise ? "if.else." + id : endLabel;

    // 有值的 if 在各分支写入同一个结果槽，在汇合块读取。
    std::string_view resultType;
    if (ifExpr.inferredType == ast::SimpleType::I32)
      resultType = "i32";
    else if (ifExpr.inferredType == ast::SimpleType::Bool)
      resultType = "i1";
    else if (ifExpr.inferredType != ast::SimpleType::Unit)
      throw std::logic_error("unsupported if result type in IR generation");

    const auto resultSlot = "%if.result." + id;
    if (!resultType.empty())
      slots << "  " << resultSlot << " = alloca " << resultType << '\n';

    const auto emitBranch = [&](const ast::Block &branch)
    {
      const auto value = block(branch);
      if (!resultType.empty())
        body << "  store " << resultType << ' ' << value << ", ptr " << resultSlot << '\n';
      body << "  br label %" << endLabel << "\n\n";
    };

    for (std::size_t i = 0; i < ifExpr.branches.size(); ++i)
    {
      const auto &branch = ifExpr.branches[i];
      const auto condition = expression(*branch.condition);
      const auto branchId = std::to_string(nextId++);
      const auto thenLabel = "if.then." + branchId;
      const bool hasElif = i + 1 < ifExpr.branches.size();
      const auto falseLabel = hasElif ? "if.elif." + branchId : elseLabel;

      conditionalBranch(condition, thenLabel, falseLabel);
      body << thenLabel << ":\n";
      emitBranch(branch.body);

      // 只有上一个条件为假，才会进入下一个 elif 的条件块。
      if (hasElif)
        body << falseLabel << ":\n";
    }
    if (ifExpr.otherwise)
    {
      body << elseLabel << ":\n";
      emitBranch(*ifExpr.otherwise);
    }
    body << endLabel << ":\n";
    if (resultType.empty())
      return "zeroinitializer";

    const auto value = "%v." + std::to_string(nextId++);
    body << "  " << value << " = load " << resultType << ", ptr " << resultSlot << '\n';
    return value;
  }
}
