#include "semantic/symbol_table.hpp"

#include <cassert>

namespace gibc::semantic
{
  void SymbolTable::enterScope()
  {
    scopes.emplace_back();
  }

  void SymbolTable::leaveScope()
  {
    assert(scopes.size() > 1);
    scopes.pop_back();
  }

  std::pair<const Symbol &, bool> SymbolTable::insert(const ast::Name &name, SymbolKind kind, ast::TypeRef type,
                                                      bool isMutable)
  {
    const auto [entry, inserted] =
      scopes.back().emplace(name.text, Symbol{nextId, name.range, kind, std::move(type), isMutable});
    if (inserted)
      ++nextId;
    return {entry->second, inserted};
  }

  const Symbol *SymbolTable::lookup(const std::string &name) const
  {
    for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
    {
      const auto entry = scope->find(name);
      if (entry != scope->end())
        return &entry->second;
    }
    return nullptr;
  }
}
