#include "generator_impl.hpp"

#include <stdexcept>

namespace gibc::ir
{
  namespace
  {
    std::string functionName(const ast::FnItem &function)
    {
      return "@gib.fn." + std::to_string(function.name.symbol.value());
    }
  }

  void FunctionEmitter::emit(const ast::FnItem &function, std::ostream &out)
  {
    if (function.body.tail && function.body.tail->inferredType != ast::SimpleType::Unit)
      throw std::logic_error("expected a unit return type in IR generation");
    block(function.body);

    for (const auto intrinsic : overflowIntrinsics)
      out << "declare { i32, i1 } " << intrinsic << "(i32, i32)\n";
    out << "\ndefine internal void " << functionName(function) << "() {\n"
        << "entry:\n"
        << slots.str() << body.str() << "  ret void\n";
    if (!overflowIntrinsics.empty())
      out << "\npanic.overflow:\n"
             "  call void @gib_panic(i32 1)\n"
             "  unreachable\n";
    if (needsZeroDivisorPanic)
      out << "\npanic.divzero:\n"
             "  call void @gib_panic(i32 2)\n"
             "  unreachable\n";
    out << "}\n";
  }

  void generate(const ast::Program &program, std::ostream &out)
  {
    if (program.items.size() != 1)
      throw std::logic_error("expected one entry function in IR generation");
    const auto &main = dynamic_cast<const ast::FnItem &>(*program.items.front());
    std::ostringstream module;
    module << "target triple = \"x86_64-w64-windows-gnu\"\n\n"
              "declare void @gib_panic(i32) noreturn\n";
    FunctionEmitter{}.emit(main, module);
    module << "\ndefine i32 @main() {\n"
           << "entry:\n"
           << "  call void " << functionName(main) << "()\n"
           << "  ret i32 0\n"
           << "}\n";
    out << module.str();
  }
}
