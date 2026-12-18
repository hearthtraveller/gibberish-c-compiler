#include "driver.hpp"

#include "ast/printer.hpp"
#include "ir/generator.hpp"
#include "lexer/lexer.hpp"
#include "lexer/printer.hpp"
#include "parser/parser.hpp"
#include "semantic/analyzer.hpp"
#include "utils/diagnostic.hpp"

#include <fstream>
#include <iterator>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace gibc::driver
{
  namespace
  {
    std::string readSource(const std::string &path)
    {
      std::ifstream input(path, std::ios::binary);
      if (!input)
        throw std::runtime_error("cannot open source file");

      return {std::istreambuf_iterator<char>(input), {}};
    }

    void compile(std::string source, Output output, std::ostream &out)
    {
      lexer::Lexer lexer(std::move(source));
      const auto tokens = lexer.tokenize();
      switch (output)
      {
      case Output::Tokens:
        lexer::print(tokens, out);
        break;
      case Output::Ast:
        ast::print(parser::parse(tokens), out);
        break;
      case Output::Check:
      case Output::Ir:
      {
        auto program = parser::parse(tokens);
        const auto model = semantic::analyze(program);
        if (output == Output::Ir)
          ir::generate(model, out);
        break;
      }
      }
    }
  }

  int run(const Options &options, std::ostream &out, std::ostream &errors)
  {
    try
    {
      compile(readSource(options.sourcePath), options.output, out);
      out.flush();
      if (!out)
        throw std::runtime_error("cannot write compiler output");
      return 0;
    }
    catch (const Diagnostic &error)
    {
      errors << formatDiagnostic(error, options.sourcePath) << '\n';
    }
    catch (const std::exception &error)
    {
      errors << options.sourcePath << ": " << error.what() << '\n';
    }
    return 1;
  }
}
