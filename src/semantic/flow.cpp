#include "analyzer_impl.hpp"

namespace gibc::semantic
{
  using namespace ast;

  Analyzer::Flow Analyzer::sequence(Flow first, Flow second)
  {
    return {first.normal && second.normal, first.breaks || (first.normal && second.breaks),
            first.continues || (first.normal && second.continues)};
  }

  Analyzer::Flow Analyzer::preview(const Block &block)
  {
    Flow result;
    for (const auto &stmt : block.statements)
    {
      if (!result.normal)
        break;
      result = sequence(result, preview(*stmt));
    }
    if (result.normal && block.tail)
      result = sequence(result, preview(*block.tail));
    return result;
  }

  Analyzer::Flow Analyzer::preview(const Stmt &stmt)
  {
    if (const auto found = previewFlows.find(&stmt); found != previewFlows.end())
      return found->second;
    Flow result;
    if (const auto *v = dynamic_cast<const DeclStmt *>(&stmt))
      result = preview(*v->initializer);
    else if (const auto *v = dynamic_cast<const AssignStmt *>(&stmt))
      result = sequence(preview(*v->value), preview(*v->target));
    else if (const auto *v = dynamic_cast<const ExprStmt *>(&stmt))
      result = preview(*v->expression);
    else if (const auto *v = dynamic_cast<const ReturnStmt *>(&stmt))
    {
      result = v->value ? preview(*v->value) : Flow{};
      result.normal = false;
    }
    else if (dynamic_cast<const BreakStmt *>(&stmt))
      result = {false, true, false};
    else if (dynamic_cast<const ContinueStmt *>(&stmt))
      result = {false, false, true};
    else if (const auto *v = dynamic_cast<const WhileStmt *>(&stmt))
    {
      result = preview(*v->condition);
      const auto body = preview(v->body);
      const auto *literal = dynamic_cast<const BoolLiteral *>(v->condition.get());
      result.normal = result.normal && (!literal || !literal->value || body.breaks);
    }
    else if (const auto *v = dynamic_cast<const LoopStmt *>(&stmt))
      result = {preview(v->body).breaks, false, false};
    else if (const auto *v = dynamic_cast<const ForInStmt *>(&stmt))
      result = preview(*v->iterable);
    previewFlows.emplace(&stmt, result);
    return result;
  }

  Analyzer::Flow Analyzer::preview(const Expr &expr)
  {
    if (const auto found = previewFlows.find(&expr); found != previewFlows.end())
      return found->second;
    Flow result;
    const auto take = [&](const ExprPtr &child)
    {
      if (child)
        result = sequence(result, preview(*child));
    };
    const auto fields = [&](const std::vector<FieldInit> &values)
    {
      for (const auto &field : values)
        take(field.value);
    };
    if (const auto *v = dynamic_cast<const BlockExpr *>(&expr))
      result = preview(v->body);
    else if (const auto *v = dynamic_cast<const UnaryExpr *>(&expr))
      take(v->operand);
    else if (const auto *v = dynamic_cast<const CastExpr *>(&expr))
      take(v->operand);
    else if (const auto *v = dynamic_cast<const BinaryExpr *>(&expr))
    {
      take(v->left);
      const auto right = preview(*v->right);
      const bool normal = result.normal;
      result = sequence(result, right);
      if (v->op == BinaryOp::And || v->op == BinaryOp::Or)
        result.normal = normal;
    }
    else if (const auto *v = dynamic_cast<const RangeExpr *>(&expr))
    {
      take(v->start);
      take(v->end);
      take(v->step);
    }
    else if (const auto *v = dynamic_cast<const CallExpr *>(&expr))
    {
      take(v->callee);
      for (const auto &argument : v->arguments)
        take(argument);
    }
    else if (const auto *v = dynamic_cast<const MemberExpr *>(&expr))
      take(v->object);
    else if (const auto *v = dynamic_cast<const TupleIndexExpr *>(&expr))
      take(v->object);
    else if (const auto *v = dynamic_cast<const IndexExpr *>(&expr))
    {
      take(v->object);
      take(v->index);
    }
    else if (const auto *v = dynamic_cast<const TupleExpr *>(&expr))
    {
      for (const auto &item : v->elements)
        take(item);
    }
    else if (const auto *v = dynamic_cast<const ListExpr *>(&expr))
    {
      for (const auto &item : v->elements)
        take(item);
    }
    else if (const auto *v = dynamic_cast<const DictExpr *>(&expr))
    {
      for (const auto &entry : v->entries)
      {
        take(entry.key);
        take(entry.value);
      }
    }
    else if (const auto *v = dynamic_cast<const RecordExpr *>(&expr))
      fields(v->fields);
    else if (const auto *v = dynamic_cast<const StructExpr *>(&expr))
      fields(v->fields);
    else if (const auto *v = dynamic_cast<const RecordVariantExpr *>(&expr))
      fields(v->payload.fields);
    else if (const auto *v = dynamic_cast<const IfExpr *>(&expr))
    {
      Flow remaining;
      result = {false, false, false};
      for (const auto &branch : v->branches)
      {
        remaining = sequence(remaining, preview(*branch.condition));
        const auto arm = sequence(remaining, preview(branch.body));
        result.normal = result.normal || arm.normal;
        result.breaks = result.breaks || arm.breaks;
        result.continues = result.continues || arm.continues;
      }
      const auto last = v->otherwise ? sequence(remaining, preview(*v->otherwise)) : remaining;
      result = {result.normal || last.normal, result.breaks || last.breaks, result.continues || last.continues};
    }
    else if (const auto *v = dynamic_cast<const MatchExpr *>(&expr))
    {
      const auto subject = preview(*v->subject);
      result = {false, subject.breaks, subject.continues};
      for (const auto &branch : v->arms)
      {
        const auto guard = branch.guard ? preview(*branch.guard) : Flow{};
        const auto arm = sequence(subject, sequence(guard, preview(*branch.result)));
        result = {result.normal || arm.normal, result.breaks || arm.breaks, result.continues || arm.continues};
      }
    }
    previewFlows.emplace(&expr, result);
    return result;
  }
}
