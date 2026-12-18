#pragma once

#include "ast/visitor.hpp"
#include "ast/value_type.hpp"
#include "utils/source.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

namespace gibc::ast
{
  struct Node
  {
    explicit Node(SourceRange range = {}) : range(range)
    {
    }

    virtual ~Node() = default;
    virtual void accept(Visitor &visitor) const = 0;

    SourceRange range;
  };

  struct Type : Node
  {
    using Node::Node;
  };

  enum class SimpleType;

  struct Expr : Node
  {
    using Node::Node;

    TypeRef inferredType;
    bool alwaysExits = false;
  };

  struct Pattern : Node
  {
    using Node::Node;
  };

  struct Stmt : Node
  {
    using Node::Node;
    bool alwaysExits = false;
  };

  struct Item : Node
  {
    using Node::Node;
  };

  using TypePtr = std::unique_ptr<Type>;
  using ExprPtr = std::unique_ptr<Expr>;
  using PatternPtr = std::unique_ptr<Pattern>;
  using StmtPtr = std::unique_ptr<Stmt>;
  using ItemPtr = std::unique_ptr<Item>;

  using SymbolId = std::size_t;

  struct Name
  {
    std::string text;
    SourceRange range;
    std::optional<SymbolId> symbol = std::nullopt;
  };

  struct QualifiedPath
  {
    Name owner;
    Name member;
    SourceRange range;
  };
}
