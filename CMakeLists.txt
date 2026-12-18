cmake_minimum_required(VERSION 3.16)
project(GibCC DESCRIPTION "Compiler for the Gibberish language" LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options(/W4 /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_subdirectory(lib)

add_library(gibc_core STATIC
    src/driver.cpp
    src/ir/generator.cpp
    src/ir/statement.cpp
    src/ir/expression.cpp
    src/ast/printer.cpp
    src/semantic/analyzer.cpp
    src/semantic/expression.cpp
    src/semantic/inference.cpp
    src/semantic/flow.cpp
    src/semantic/statement.cpp
    src/semantic/type.cpp
    src/semantic/symbol_table.cpp
    src/utils/diagnostic.cpp
    src/utils/utf8.cpp
    src/utils/escape.cpp
    src/parser/parser.cpp
    src/parser/parser_item.cpp
    src/parser/parser_type.cpp
    src/parser/parser_pattern.cpp
    src/parser/parser_statement.cpp
    src/parser/parser_expression.cpp
    src/parser/parser_literal.cpp
    src/lexer/printer.cpp
    src/lexer/token.cpp
    src/lexer/cursor.cpp
    src/lexer/lexer.cpp
    src/lexer/number.cpp
    src/lexer/literal.cpp
)
target_include_directories(gibc_core PUBLIC include)
target_include_directories(gibc_core PRIVATE runtime)

add_executable(gibc src/main.cpp)
target_link_libraries(gibc PRIVATE gibc_core CLI11::CLI11)

add_library(gib_runtime STATIC runtime/runtime.cpp runtime/io.cpp runtime/panic.c src/utils/utf8.cpp)
target_include_directories(gib_runtime PRIVATE include)
set_target_properties(gib_runtime PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

install(TARGETS gibc RUNTIME DESTINATION bin)
install(FILES runtime/panic.c DESTINATION share/gibc/runtime)
install(TARGETS gib_runtime ARCHIVE DESTINATION lib)
install(FILES runtime/runtime.h DESTINATION include/gibc)
install(FILES LICENSE DESTINATION share/licenses/gibc)
install(FILES lib/CLI11/LICENSE DESTINATION share/licenses/gibc/CLI11)
