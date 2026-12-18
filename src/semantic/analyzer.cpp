#include "analyzer_impl.hpp"

#include <algorithm>
#include <limits>

namespace gibc::semantic
{
  using namespace ast;
  using K = ValueKind;

  void Analyzer::fail(SourceRange range, const std::string &message)
  {
    throw Diagnostic(Stage::Semantic, range.begin, message);
  }

  void Analyzer::require(const TypeRef &actual, const TypeRef &expected, SourceRange range)
  {
    if (actual->kind != K::Never && expected && !sameType(actual, expected))
      fail(range, "expected " + typeName(expected) + ", got " + typeName(actual));
  }

  TypeRef Analyzer::merge(TypeRef left, TypeRef right, SourceRange range)
  {
    if (!left || left->kind == K::Never)
      return right;
    require(right, left, range);
    return left;
  }

  TypeRef Analyzer::recordType(const std::vector<Field> &fields)
  {
    std::map<std::string, TypeRef> sorted;
    for (const auto &field : fields)
      if (!sorted.emplace(field.name.text, type(*field.type)).second)
        fail(field.range, "duplicate field '" + field.name.text + "'");
    std::vector<std::string> names;
    std::vector<TypeRef> members;
    for (const auto &[name, member] : sorted)
    {
      names.push_back(name);
      members.push_back(member);
    }
    return valueType(K::Record, std::move(members), std::move(names));
  }

  TypeRef Analyzer::type(const Type &syntax)
  {
    if (const auto *v = dynamic_cast<const BuiltinType *>(&syntax))
      return valueType(static_cast<K>(v->kind));
    if (const auto *v = dynamic_cast<const NamedType *>(&syntax))
    {
      const auto found = model.definitions.find(v->name.text);
      if (found == model.definitions.end())
        fail(syntax.range, "unknown type '" + v->name.text + "'");
      return found->second.type;
    }
    if (const auto *v = dynamic_cast<const ListType *>(&syntax))
      return valueType(K::List, {type(*v->element)});
    if (const auto *v = dynamic_cast<const DictType *>(&syntax))
    {
      const auto key = type(*v->key);
      return valueType(K::Dict, {key, type(*v->value)});
    }
    if (const auto *v = dynamic_cast<const TupleType *>(&syntax))
    {
      std::vector<TypeRef> members;
      for (const auto &member : v->elements)
        members.push_back(type(*member));
      return valueType(K::Tuple, std::move(members));
    }
    if (const auto *v = dynamic_cast<const RecordType *>(&syntax))
      return recordType(v->fields);
    fail(syntax.range, "unsupported type");
  }

  bool Analyzer::keyType(const TypeRef &t, std::set<std::string> &visited) const
  {
    if (t->kind == K::List || t->kind == K::Dict || t->kind == K::Struct)
      return false;
    if (t->kind == K::Enum)
    {
      if (!visited.insert(t->name).second)
        return true;
      for (const auto &payload : model.definitions.at(t->name).payloads)
        if (!keyType(payload, visited))
          return false;
    }
    for (const auto &member : t->elements)
      if (!keyType(member, visited))
        return false;
    return true;
  }

  void Analyzer::validateKey(const TypeRef &t, SourceRange range) const
  {
    if (t->kind == K::Dict)
    {
      std::set<std::string> visited;
      if (!keyType(t->elements[0], visited))
        fail(range, "dictionary keys must be recursively immutable");
    }
    for (const auto &member : t->elements)
      validateKey(member, range);
  }

  void Analyzer::declare(Name &name, TypeRef t, bool isMutable, SymbolKind kind)
  {
    const auto [symbol, inserted] = symbols.insert(name, kind, std::move(t), isMutable);
    if (!inserted)
      fail(name.range, "duplicate declaration of '" + name.text + "'");
    name.symbol = symbol.id;
  }

  TypeRef Analyzer::variable(Name &name, bool writing)
  {
    const auto *symbol = symbols.lookup(name.text);
    if (!symbol)
      fail(name.range, "undeclared name '" + name.text + "'");
    if (writing && (symbol->kind != SymbolKind::Local || !symbol->isMutable))
      fail(name.range, "binding '" + name.text + "' is immutable");
    name.symbol = symbol->id;
    return symbol->type;
  }

  void Analyzer::registerFunction(FnItem &fn, TypeRef owner)
  {
    if (fn.receiver && !owner)
      fail(fn.range, "receiver requires an impl");
    std::vector<TypeRef> parameters;
    if (fn.receiver)
      parameters.push_back(owner);
    for (const auto &param : fn.params)
      parameters.push_back(type(*param.type));
    auto result = fn.returnType ? type(*fn.returnType) : valueType(K::Unit);
    const auto name = owner ? owner->name + "::" + fn.name.text : fn.name.text;
    if (name == "print" || name == "error")
      fail(fn.name.range, "reserved builtin name");
    Name symbolName{name, fn.name.range, {}};
    auto signature = parameters;
    signature.push_back(result);
    declare(symbolName, valueType(K::Function, signature), false, SymbolKind::Function);
    fn.name.symbol = symbolName.symbol;
    model.callableNames.emplace(name, *fn.name.symbol);
    model.functions.emplace(*fn.name.symbol, Function{&fn, owner, std::move(parameters), result});
  }

  void Analyzer::checkFunction(Function &fn)
  {
    returnType = fn.result;
    receiverType = fn.owner;
    symbols.enterScope();
    if (fn.syntax->receiver)
    {
      Name self{"self", fn.syntax->receiver->range, {}};
      declare(self, fn.owner, fn.syntax->receiver->isMutable);
      fn.syntax->receiver->symbol = self.symbol;
    }
    for (auto &param : fn.syntax->params)
      declare(param.name, type(*param.type), param.isMutable);
    const auto bodyType = block(fn.syntax->body, fn.result);
    require(bodyType, fn.result, fn.syntax->body.range);
    symbols.leaveScope();
  }

  Model Analyzer::analyze(Program &program)
  {
    for (auto &item : program.items)
    {
      Name *name = nullptr;
      K kind = K::Struct;
      if (auto *s = dynamic_cast<StructItem *>(item.get()))
        name = &s->name;
      if (auto *e = dynamic_cast<EnumItem *>(item.get()))
      {
        name = &e->name;
        kind = K::Enum;
      }
      if (name)
      {
        if (!model.definitions
               .emplace(name->text,
                        Definition{valueType(kind, {}, {}, name->text), {}, {}, {}, {}, model.definitions.size() + 1})
               .second)
          fail(name->range, "duplicate type '" + name->text + "'");
      }
    }
    for (auto &item : program.items)
    {
      if (auto *s = dynamic_cast<StructItem *>(item.get()))
      {
        auto &definition = model.definitions.at(s->name.text);
        auto record = recordType(s->fields);
        definition.fields = record->names;
        definition.members = record->elements;
      }
      else if (auto *e = dynamic_cast<EnumItem *>(item.get()))
      {
        auto &definition = model.definitions.at(e->name.text);
        for (auto &variant : e->variants)
        {
          if (std::find(definition.variants.begin(), definition.variants.end(), variant.name.text) !=
              definition.variants.end())
            fail(variant.range, "duplicate enum variant");
          definition.variants.push_back(variant.name.text);
          definition.payloads.push_back(type(*variant.payload));
        }
      }
    }
    for (auto &item : program.items)
    {
      if (auto *fn = dynamic_cast<FnItem *>(item.get()))
        registerFunction(*fn);
      else if (auto *impl = dynamic_cast<ImplItem *>(item.get()))
      {
        const auto found = model.definitions.find(impl->target.text);
        if (found == model.definitions.end() || found->second.type->kind != K::Struct)
          fail(impl->range, "impl requires a declared struct");
        for (auto &fn : impl->functions)
          registerFunction(fn, found->second.type);
      }
    }
    for (const auto &[name, definition] : model.definitions)
    {
      for (const auto &member : definition.members)
        validateKey(member, program.range);
      for (const auto &payload : definition.payloads)
        validateKey(payload, program.range);
    }
    const auto main = model.callableNames.find("main");
    if (main == model.callableNames.end())
      fail(program.range, "missing entry function 'main'");
    model.entry = main->second;
    const auto &entry = model.functions.at(model.entry);
    if (!entry.parameters.empty() || entry.result->kind != K::Unit)
      fail(entry.syntax->range, "main must have no parameters and return ()");
    for (auto &[id, fn] : model.functions)
    {
      for (const auto &param : fn.parameters)
        validateKey(param, fn.syntax->range);
      validateKey(fn.result, fn.syntax->range);
      checkFunction(fn);
    }
    return std::move(model);
  }

  Model analyze(Program &program)
  {
    return Analyzer{}.analyze(program);
  }
}
