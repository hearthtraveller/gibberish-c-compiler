#include "generator_impl.hpp"

#include <iomanip>
#include <stdexcept>

namespace gibc::ir
{
  using namespace ast;
  using K = ValueKind;

  static_assert(static_cast<int>(K::I32) == GIB_RT_I32);
  static_assert(static_cast<int>(K::U32) == GIB_RT_U32);
  static_assert(static_cast<int>(K::I64) == GIB_RT_I64);
  static_assert(static_cast<int>(K::F64) == GIB_RT_F64);
  static_assert(static_cast<int>(K::Bool) == GIB_RT_BOOL);
  static_assert(static_cast<int>(K::Char) == GIB_RT_CHAR);
  static_assert(static_cast<int>(K::Str) == GIB_RT_STR);
  static_assert(static_cast<int>(K::Unit) == GIB_RT_UNIT);
  static_assert(static_cast<int>(K::List) == GIB_RT_LIST);
  static_assert(static_cast<int>(K::Dict) == GIB_RT_DICT);
  static_assert(static_cast<int>(K::Tuple) == GIB_RT_TUPLE);
  static_assert(static_cast<int>(K::Record) == GIB_RT_RECORD);
  static_assert(static_cast<int>(K::Struct) == GIB_RT_STRUCT);
  static_assert(static_cast<int>(K::Enum) == GIB_RT_ENUM);

  std::string llvmType(const TypeRef &t, bool result)
  {
    switch (t->kind)
    {
    case K::I32:
    case K::U32:
    case K::Char:
      return "i32";
    case K::I64:
      return "i64";
    case K::Bool:
      return "i1";
    case K::F64:
      return "double";
    case K::Unit:
      return result ? "void" : "{}";
    case K::Never:
      return "void";
    case K::Tuple:
    case K::Record:
    {
      std::string result = "{ ";
      for (size_t i = 0; i < t->elements.size(); ++i)
      {
        if (i)
          result += ", ";
        result += llvmType(t->elements[i]);
      }
      return result + " }";
    }
    default:
      return "ptr";
    }
  }

  std::string functionName(SymbolId id)
  {
    return "@gib.fn." + std::to_string(id);
  }

  std::string ModuleEmitter::constant(const std::string &bytes)
  {
    const auto name = "@gib.str." + std::to_string(nextConstant++);
    globals << name << " = private unnamed_addr constant [" << bytes.size() << " x i8] c\"";
    constexpr char digits[] = "0123456789ABCDEF";
    for (const unsigned char c : bytes)
      globals << '\\' << digits[c >> 4] << digits[c & 15];
    globals << "\"\n";
    return name;
  }

  void ModuleEmitter::emit(std::ostream &out)
  {
    std::ostringstream functions;
    for (const auto &[id, fn] : model.functions)
      FunctionEmitter(*this, fn).emit(functions);
    out << "target triple = \"x86_64-w64-windows-gnu\"\n\n" << globals.str();
    for (const auto &declaration : declarations)
      out << declaration << '\n';
    out << '\n' << functions.str();
    out << "define i32 @main() {\nentry:\n  call void " << functionName(model.entry) << "()\n";
    if (declarations.count("declare void @gib_rt_shutdown()"))
      out << "  call void @gib_rt_shutdown()\n";
    out << "  ret i32 0\n}\n";
  }

  std::string FunctionEmitter::temp()
  {
    return "%v." + std::to_string(nextId++);
  }
  std::string FunctionEmitter::label()
  {
    return "bb." + std::to_string(nextId++);
  }
  std::string FunctionEmitter::instruction(const std::string &rhs)
  {
    if (terminated)
      return "poison";
    const auto value = temp();
    body << "  " << value << " = " << rhs << '\n';
    return value;
  }

  std::string FunctionEmitter::runtime(const std::string &ret, const std::string &name, const Arguments &args)
  {
    if (terminated)
      return ret == "ptr" ? "null" : "poison";
    std::string declaration = "declare " + ret + " @" + name + "(";
    std::string call = "call " + ret + " @" + name + "(";
    for (size_t i = 0; i < args.size(); ++i)
    {
      if (i)
      {
        declaration += ", ";
        call += ", ";
      }
      declaration += args[i].first;
      call += args[i].first + " " + args[i].second;
    }
    module.declarations.insert(declaration + ")");
    if (name.compare(0, 7, "gib_rt_") == 0)
    {
      module.declarations.insert("declare void @gib_rt_shutdown()");
    }
    call += ')';
    if (ret == "void")
    {
      body << "  " << call << '\n';
      return {};
    }
    const auto value = instruction(call);
    return ret == "ptr" ? rootPointer(value) : value;
  }

  void FunctionEmitter::start(const std::string &name)
  {
    body << '\n' << name << ":\n";
    terminated = false;
  }
  void FunctionEmitter::jump(const std::string &name)
  {
    if (!terminated)
      body << "  br label %" << name << '\n';
    terminated = true;
  }
  void FunctionEmitter::branch(const std::string &condition, const std::string &yes, const std::string &no)
  {
    if (terminated)
      return;
    body << "  br i1 " << condition << ", label %" << yes << ", label %" << no << '\n';
    terminated = true;
  }
  void FunctionEmitter::guard(const std::string &bad, int code)
  {
    if (terminated)
      return;
    const auto panic = label(), next = label();
    branch(bad, panic, next);
    start(panic);
    runtime("void", "gib_panic", {{"i32", std::to_string(code)}});
    body << "  unreachable\n";
    terminated = true;
    start(next);
  }
  std::string FunctionEmitter::slot(SymbolId id, TypeRef t)
  {
    const auto name = "%slot." + std::to_string(id);
    if (allocated.insert(id).second)
    {
      slots << "  " << name << " = alloca " << llvmType(t) << '\n';
      slots << "  store " << llvmType(t) << " zeroinitializer, ptr " << name << '\n';
      rootStorage(name, t);
    }
    return name;
  }
  std::string FunctionEmitter::scratch(TypeRef t)
  {
    const auto name = "%result." + std::to_string(nextId++);
    slots << "  " << name << " = alloca " << llvmType(t) << '\n';
    slots << "  store " << llvmType(t) << " zeroinitializer, ptr " << name << '\n';
    rootStorage(name, t);
    return name;
  }
  Value FunctionEmitter::load(const std::string &name, TypeRef t)
  {
    return protect({t, instruction("load " + llvmType(t) + ", ptr " + name)});
  }
  void FunctionEmitter::store(const std::string &name, const Value &v)
  {
    if (!terminated)
      body << "  store " << llvmType(v.type) << ' ' << v.name << ", ptr " << name << '\n';
  }
  void FunctionEmitter::cleanup(size_t first)
  {
    for (size_t i = loops.size(); i > first; --i)
      if (!loops[i - 1].iterable.empty())
        runtime("void", "gib_rt_iter_end", {{"ptr", loops[i - 1].iterable}});
  }
  void FunctionEmitter::rootStorage(const std::string &address, TypeRef type)
  {
    if (llvmType(type) == "ptr")
    {
      roots.push_back(address);
      return;
    }
    if (type->kind != K::Tuple && type->kind != K::Record)
      return;
    for (size_t i = 0; i < type->elements.size(); ++i)
    {
      const auto field = "%gc.field." + std::to_string(nextId++);
      slots << "  " << field << " = getelementptr " << llvmType(type) << ", ptr " << address << ", i32 0, i32 " << i
            << '\n';
      rootStorage(field, type->elements[i]);
    }
  }
  std::string FunctionEmitter::rootPointer(const std::string &pointer)
  {
    store(scratch(valueType(K::Str)), {valueType(K::Str), pointer});
    return pointer;
  }
  Value FunctionEmitter::protect(Value value)
  {
    if (terminated)
      return value;
    if (llvmType(value.type) == "ptr")
      rootPointer(value.name);
    else if (value.type->kind == K::Tuple || value.type->kind == K::Record)
      store(scratch(value.type), value);
    return value;
  }
  void FunctionEmitter::result(Value value)
  {
    if (terminated)
      return;
    cleanup(0);
    body << "  call void @gib_rt_frame_leave(i64 %gc.frame)\n";
    if (function.result->kind == K::Unit)
      body << "  ret void\n";
    else
      body << "  ret " << llvmType(function.result) << ' ' << value.name << '\n';
    terminated = true;
  }
  void FunctionEmitter::emit(std::ostream &out)
  {
    size_t i = 0;
    if (function.syntax->receiver)
    {
      const auto id = *function.syntax->receiver->symbol;
      store(slot(id, function.owner), {function.owner, "%arg.0"});
      ++i;
    }
    for (const auto &param : function.syntax->params)
    {
      const auto t = function.parameters[i];
      store(slot(*param.name.symbol, t), {t, "%arg." + std::to_string(i)});
      ++i;
    }
    auto value = block(function.syntax->body);
    result(value);
    out << "define internal " << llvmType(function.result, true) << ' ' << functionName(*function.syntax->name.symbol)
        << '(';
    for (size_t p = 0; p < function.parameters.size(); ++p)
    {
      if (p)
        out << ", ";
      out << llvmType(function.parameters[p]) << " %arg." << p;
    }
    out << ") {\nentry:\n" << slots.str();
    auto instructions = body.str();
    if (roots.empty())
    {
      const std::string leave = "  call void @gib_rt_frame_leave(i64 %gc.frame)\n";
      for (auto pos = instructions.find(leave); pos != std::string::npos; pos = instructions.find(leave))
        instructions.erase(pos, leave.size());
    }
    else
    {
      module.declarations.insert("declare i64 @gib_rt_frame_enter()");
      module.declarations.insert("declare void @gib_rt_root(ptr)");
      module.declarations.insert("declare void @gib_rt_frame_leave(i64)");
      out << "  %gc.frame = call i64 @gib_rt_frame_enter()\n";
      for (const auto &root : roots)
        out << "  call void @gib_rt_root(ptr " << root << ")\n";
    }
    out << instructions << "}\n\n";
  }

  void generate(const semantic::Model &model, std::ostream &out)
  {
    std::ostringstream module;
    ModuleEmitter(model).emit(module);
    out << module.str();
  }
}
