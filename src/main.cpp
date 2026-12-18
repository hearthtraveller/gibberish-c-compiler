#include "driver.hpp"

#include <CLI11.hpp>

#include <iostream>

namespace
{
  struct OutputOption
  {
    const char *flag;
    const char *description;
    gibc::driver::Output output;
    bool selected = false;
  };
}

int main(int argc, char **argv)
{
  CLI::App app{"GibCC - Compiler for the Gibberish language"};
  gibc::driver::Options options;
  OutputOption outputOptions[] = {
    {"--tokens", "Print a token table with source positions (default)", gibc::driver::Output::Tokens},
    {"--ast", "Print the abstract syntax tree", gibc::driver::Output::Ast},
    {"--check", "Check names and types through the M6.1 milestones", gibc::driver::Output::Check},
    {"--ir", "Emit LLVM IR through the M6.1 milestones", gibc::driver::Output::Ir},
  };
  app.add_option("source", options.sourcePath, "Gibberish source file (.gib)")->required()->check(CLI::ExistingFile);
  auto *outputs = app.add_option_group("Output");
  outputs->require_option(0, 1);
  for (auto &option : outputOptions)
    outputs->add_flag(option.flag, option.selected, option.description);
  CLI11_PARSE(app, argc, argv);

  for (const auto &option : outputOptions)
  {
    if (option.selected)
      options.output = option.output;
  }
  return gibc::driver::run(options, std::cout, std::cerr);
}
