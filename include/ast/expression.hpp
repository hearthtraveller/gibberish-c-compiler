#pragma once

#include "ast/pattern.hpp"
#include "ast/types.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace gibc::ast
{
  struct Block
  {
    std::vector<StmtPtr> statements;
    ExprPtr tail;
    SourceRange range;
  };

  struct VariableExpr final : Expr
  {
    explicit VariableExpr(Name name) : Expr(name.range), name(std::move(name))
    {
    }

    Name name;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct PathExpr final : Expr
  {
    explicit PathExpr(QualifiedPath path) : Expr(path.range), path(std::move(path))
    {
    }

    QualifiedPath path;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct SelfExpr final : Expr
  {
    using Expr::Expr;
    std::optional<SymbolId> symbol;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  // 运算与转换
  enum class UnaryOp
  {
    Neg,
    Not
  };

  enum class BinaryOp
  {
    Add,
    Sub,
    Mul,
    Div,
    Mod,
    Lt,
    Le,
    Gt,
    Ge,
    Eq,
    Ne,
    And,
    Or
  };

  struct UnaryExpr final : Expr
  {
    explicit UnaryExpr(UnaryOp op, ExprPtr operand, SourceRange range = {})
      : Expr(range), op(op), operand(std::move(operand))
    {
    }

    UnaryOp op;
    ExprPtr operand;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct BinaryExpr final : Expr
  {
    explicit BinaryExpr(ExprPtr left, BinaryOp op, ExprPtr right, SourceRange range = {})
      : Expr(range), left(std::move(left)), op(op), right(std::move(right))
    {
    }

    ExprPtr left;
    BinaryOp op;
    ExprPtr right;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct RangeExpr final : Expr
  {
    explicit RangeExpr(ExprPtr start, ExprPtr end, bool inclusive, SourceRange range = {})
      : Expr(range), start(std::move(start)), end(std::move(end)), inclusive(inclusive)
    {
    }

    ExprPtr start;
    ExprPtr end;
    bool inclusive;
    ExprPtr step;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct CastExpr final : Expr
  {
    explicit CastExpr(ExprPtr operand, TypePtr target, SourceRange range = {})
      : Expr(range), operand(std::move(operand)), target(std::move(target))
    {
    }

    ExprPtr operand;
    TypePtr target;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct CallExpr final : Expr
  {
    enum class Kind
    {
      Function,
      Method,
      Builtin,
      Variant,
      Output,
      Input
    };
    explicit CallExpr(ExprPtr callee, SourceRange range = {}) : Expr(range), callee(std::move(callee))
    {
    }

    ExprPtr callee;
    std::vector<ExprPtr> arguments;
    bool trailingComma = false;
    Kind resolvedKind = Kind::Function;
    std::size_t resolvedTarget = 0;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct MemberExpr final : Expr
  {
    explicit MemberExpr(ExprPtr object, Name member, SourceRange range = {})
      : Expr(range), object(std::move(object)), member(std::move(member))
    {
    }

    ExprPtr object;
    Name member;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct TupleIndexExpr final : Expr
  {
    explicit TupleIndexExpr(ExprPtr object, std::size_t index, SourceRange range = {})
      : Expr(range), object(std::move(object)), index(index)
    {
    }

    ExprPtr object;
    std::size_t index;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct IndexExpr final : Expr
  {
    explicit IndexExpr(ExprPtr object, ExprPtr index, SourceRange range = {})
      : Expr(range), object(std::move(object)), index(std::move(index))
    {
    }

    ExprPtr object;
    ExprPtr index;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct FieldInit
  {
    Name field;
    ExprPtr value;
    SourceRange range;
  };

  struct DictEntry
  {
    ExprPtr key;
    ExprPtr value;
    SourceRange range;
  };

  struct TupleExpr final : Expr
  {
    using Expr::Expr;
    std::vector<ExprPtr> elements;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct ListExpr final : Expr
  {
    using Expr::Expr;
    std::vector<ExprPtr> elements;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct DictExpr final : Expr
  {
    using Expr::Expr;
    std::vector<DictEntry> entries;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct RecordExpr final : Expr
  {
    using Expr::Expr;
    std::vector<FieldInit> fields;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct StructExpr final : Expr
  {
    explicit StructExpr(Name type, SourceRange range = {}) : Expr(range), type(std::move(type))
    {
    }

    Name type;
    std::vector<FieldInit> fields;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct RecordVariantExpr final : Expr
  {
    explicit RecordVariantExpr(QualifiedPath path, RecordExpr payload, SourceRange range = {})
      : Expr(range), path(std::move(path)), payload(std::move(payload))
    {
    }

    QualifiedPath path;
    RecordExpr payload;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  // 块与分支
  struct BlockExpr final : Expr
  {
    explicit BlockExpr(Block body) : Expr(body.range), body(std::move(body))
    {
    }

    Block body;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct IfBranch
  {
    ExprPtr condition;
    Block body;
    SourceRange range;
  };

  struct IfExpr final : Expr
  {
    using Expr::Expr;
    std::vector<IfBranch> branches;
    std::optional<Block> otherwise;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };

  struct MatchArm
  {
    PatternPtr pattern;
    ExprPtr guard;
    ExprPtr result;
    SourceRange range;
  };

  struct MatchExpr final : Expr
  {
    explicit MatchExpr(ExprPtr subject, SourceRange range = {}) : Expr(range), subject(std::move(subject))
    {
    }

    ExprPtr subject;
    std::vector<MatchArm> arms;

    void accept(Visitor &visitor) const override
    {
      visitor.visit(*this);
    }
  };
}
