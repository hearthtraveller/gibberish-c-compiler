# GibCC 开发指南

[返回首页](../README.md) · [Gibberish 语言指南](language.md) · [旧版 C 子集](legacy/c-subset.md)

## 当前实现

GibCC 是 Gibberish 的编译器。`gibc` 是命令行程序名，也是编译器的 C++ 命名空间。[构建配置](../CMakeLists.txt)将编译驱动、词法器、解析器、语义分析器、LLVM IR 生成器、诊断及 Token 和 AST 打印器编入 `gibc_core`。

[命令行入口](../src/main.cpp)通过 [CLI11 2.7.2](../lib/CLI11/README.md) 读取一个源文件路径。默认模式 `--tokens` 只做词法分析，`--ast` 继续解析并打印语法树，`--check` 继续执行[语义检查](#语义分析)，`--ir` 通过检查后输出 LLVM IR。四种模式互斥。示例使用 `.gib` 扩展名，命令行不限制文件后缀。运行 `gibc --help` 可查看参数。

`main` 只负责参数解析，把输出选项表映射为 `driver::Options`。CLI 的输出选项组最多允许选择一种模式；新增模式时扩展 `driver::Output`、选项表和驱动中的编译分派。[编译驱动](../include/driver.hpp)负责源码读取、执行所需阶段和统一诊断，`run(options, out, errors)` 接收输出流并返回退出码，不依赖 CLI11 或全局标准流。仅打印 Token 时不进入解析阶段；各阶段完成后才调用对应打印器。

词法器按 UTF-8 读取源码，行列号从 1 开始。列按 Unicode 标量值计数，制表符占一列，CR、LF 和 CRLF 各算一次换行。Token 保留源码原文，包括引号、转义和数字分隔符。扫描成功后，命令行一次性输出全部 Token。出现词法错误时，程序将文件名、错误原因和位置写入标准错误流，并以非零状态退出。

[Token 打印器](../include/lexer/printer.hpp)通过 `gibc::lexer::print(tokens, out)` 输出表格，按源码位置和类型名自动调整列宽。`Lexeme` 列完整显示原文，将实际换行、制表符等控制字符显示为转义序列，使每个 Token 各占一行。空文件或仅有空白和注释时不输出表头。

`gibc::lexer::Lexer::nextToken()` 返回 `std::optional<gibc::lexer::Token>`，输入耗尽时返回 `std::nullopt`。可以用 `while (auto token = lexer.nextToken())` 逐个读取，在循环内通过 `token->type` 匹配类型，例如 `TokenType::KwLet`、`TokenType::TypeI32` 或 `TokenType::PlusAssign`。`token->lexeme` 持有原文，词法器销毁后仍可读取。

[token.hpp](../include/lexer/token.hpp) 显式列出 `TokenType`。新增类型时，在 `Count` 之前添加枚举项，并在 [token.cpp](../src/lexer/token.cpp) 中登记类型、显示名和可选的固定拼写。例如 `{T::KwLet, "KW_LET", "let"}` 表示源码中的 `let` 对应 `TokenType::KwLet`，命令行和诊断显示 `KW_LET`。登记顺序不影响查找。编译期会检查类型是否遗漏、重复，以及固定拼写是否冲突。

扫描名称时，`fixedTokenType` 查找完整拼写，因此 `letx` 是一个标识符。扫描符号时，`longestFixedToken` 从同一首字节的候选项中选取最长前缀，例如 `..=` 优先于 `..` 和 `.`。新增符号无需调整扫描长度。

### 前端接口

[SourceLocation 与 SourceRange](../include/utils/source.hpp) 由 Token 和 AST 节点按值保存。`offset` 是从 0 开始的字节偏移，范围为左闭右开。例如，一条声明的范围从 `let` 的起点到分号的终点。

```cpp
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"

gibc::ast::Program parseExample()
{
  const auto tokens = gibc::lexer::Lexer("fn main() { let x = 1; }").tokenize();
  return gibc::parser::parse(tokens);
}
```

`Lexer::tokenize()` 从当前位置扫描到结束，只返回实际 Token，不追加结束标记。空文件或仅有空白、注释的文件得到空列表。[`gibc::parser::parse(tokens)`](../include/parser/parser.hpp) 在调用期间借用这份列表，以序列长度判断输入是否耗尽；空列表解析为空程序。返回的 AST 独立于 Token 和源码。

[Diagnostic](../include/utils/diagnostic.hpp) 通过 `stage`、`location` 和 `what()` 分别提供编译阶段、源码位置和错误原因。命令行捕获首个诊断，用 [formatDiagnostic(error, path)](../src/utils/diagnostic.cpp) 生成完整消息，例如 `demo.gib: Parser error: expected SEMICOLON, got end of input at 1:10`。输入耗尽时，诊断位置取最后一个 Token 的末尾，不包含后面的空白和注释；空列表使用偏移 0、行列 1:1。程序的源码范围从首个 Token 开始，到最后一个 Token 结束，空程序的范围为空。

### 语法分析

公共头文件 [parser.hpp](../include/parser/parser.hpp) 只声明 `parse(tokens)`。内部头文件 [parser_impl.hpp](../src/parser/parser_impl.hpp) 平铺声明 `TokenStream`、`CommaList` 和 `Parser`，供解析器的实现文件共享，调用方不依赖内部声明。构造函数和成员函数的实现放在对应的 `.cpp` 中；`Parser` 内的辅助类型、语法规则和状态字段分别集中排列。

`Parser` 按[文法](grammar.md)递归下降。每次解析使用独立的内部 Token 流。遇到 `list<i32>=` 时，[Token 流](../src/parser/parser.cpp)将 `>=` 的两个字符分别交给类型规则和赋值规则，保留各自的源码范围，原 Token 列表保持不变。

每条规则消费自己的结束符。逗号列表由 `CommaList::next()` 消费逗号和结束符，循环体只读取一个元素。调用表达式在循环结束后读取 `trailingComma()`，供名称解析判断单字段位置变体的实参写法。

[表达式](../src/parser/parser_expression.cpp)按优先级解析二元运算。右操作数只吸收优先级更高的运算，同级运算留给当前层从左向右处理。比较和区间各自禁止连续使用。控制流头部使用 `ExprContext::Header`，把紧跟名字的左花括号留给后面的块。括号内部恢复普通表达式规则。

[块和字典](../src/parser/parser_statement.cpp)共用左花括号。表达式位置的 `{:}` 表示空字典。首个 `OrExpr` 后紧跟冒号时，它是字典的第一个键。否则继续解析区间、赋值或块尾表达式。例如 `{ 0..10:2 }` 中的冒号引出步长。

`ParsedExpr` 在解析期间记录表达式独立成句时能否省略分号。独立的块、`if` 和 `match` 可以省略分号，分组、调用和运算会形成新的表达式。换行本身不结束表达式。例如 `if c { return 0; } -1` 会解析为减法，要让 `-1` 成为块尾表达式，应写成 `if c { return 0; }; -1`。

### AST 数据结构

包含 [ast/ast.hpp](../include/ast/ast.hpp) 即可使用 `gibc::ast` 下的节点。定义覆盖[完整文法](grammar.md)，各阶段可按 [P0](mvp.md) 的范围逐步实现。手工构造成功只说明 AST 能表示对应结构，不能代替语法和语义检查。

[Node](../include/ast/node.hpp) 保存左闭右开的源码范围 `range`，提供虚析构函数和只读访问入口 `accept`。按语法位置选择对应的抽象基类，父节点通过 `std::unique_ptr` 独占多态子节点。名字、参数、字段和块等固定结构按值保存。

| 基类 | 指针 | 用途 |
| --- | --- | --- |
| [Item](../include/ast/ast.hpp) | `ItemPtr` | `Program::items` 按源码顺序保存函数、结构体、枚举和实现块。方法的接收者与普通参数分开 |
| [Stmt](../include/ast/statement.hpp) | `StmtPtr` | `Block::statements` 保存声明、赋值、表达式语句、循环和跳转 |
| [Expr](../include/ast/expression.hpp) | `ExprPtr` | 表示[字面量](../include/ast/literal.hpp)、变量、运算、调用、容器、块、条件和匹配等 |
| [Pattern](../include/ast/pattern.hpp) | `PatternPtr` | 用于声明、迭代和匹配。裸名字绑定使用 `BindingPattern`，通配符使用 `WildcardPattern` |
| [Type](../include/ast/types.hpp) | `TypePtr` | 区分基本类型、具名类型、列表、字典、元组和记录 |

具体节点的类名以所属类别结尾，例如 `DeclStmt`、`VariableExpr` 和 `WildcardPattern`。字面量统一使用 `Literal` 后缀，例如 `IntegerLiteral`。

下面构造 `fn main() { let x = 42; }`，省略实际源码位置。解析时应复制标识符文本和范围，符号编号留给名称解析填写。

```cpp
#include "ast/ast.hpp"

#include <memory>
#include <utility>

gibc::ast::Program example()
{
  using namespace gibc::ast;
  Program program{};
  auto mainFn = std::make_unique<FnItem>(Name{"main", {}});
  auto x = std::make_unique<BindingPattern>(Name{"x", {}});
  auto value = std::make_unique<IntegerLiteral>(42);
  mainFn->body.statements.push_back(
    std::make_unique<DeclStmt>(BindingKind::Let, std::move(x), std::move(value)));
  program.items.push_back(std::move(mainFn));
  return program;
}
```

**可选节点**　`DeclStmt::annotation` 标注整个模式。它与 `FnItem::returnType`、`Block::tail`、`ReturnStmt::value`、`RangeExpr::step` 和 `MatchArm::guard` 都允许为空。带分号的表达式放入 `ExprStmt`，块末尾取值的表达式单独保存在 `tail`。

**遍历**　通过 `node.accept(visitor)` 调用具体节点对应的 `visit` 重载。新增具体节点时，在 [Visitor](../include/ast/visitor.hpp) 中声明对应的重载，并在[打印器](../src/ast/printer.cpp)等访问者中实现它。

**构造约定**

- 整数保存无符号幅值。负号在表达式中使用 `UnaryExpr`，在模式中使用 `NegativePattern`。后者只接收 `NumericLiteral`，即整数或浮点数字面量。目标类型的边界检查要考虑负号。字符和字符串分别保存解码后的 Unicode 标量和 UTF-8 文本。
- 字段简写展开成同名的字段与变量或绑定。普通变量使用 `VariableExpr(Name)`，以 `Name` 保存名字、标识符范围和符号编号；表达式自身的范围可包含外层分组括号。双段路径表达式使用 `PathExpr` 保存 `QualifiedPath`。调用、方法调用和位置变体构造共用 `CallExpr`，保留 `trailingComma` 供名称解析后检查单字段位置变体。
- 分组括号通过树形结构体现。`()` 用单元节点，`(x,)` 用单元素元组。零字段位置变体的载荷为空元组，空记录变体的载荷为空记录。两者在声明和模式中也分别保留。
- `IfExpr::branches` 首项是 `if`，随后依次为 `elif`。缺少 `else` 时 `otherwise` 为空。`MatchExpr` 单独保存被匹配的表达式，每个分支独立保存模式、可选守卫与结果。

### AST 打印

[打印器](../include/ast/printer.hpp)通过 `gibc::ast::print(program, out)` 输出已有的程序树。`out` 可传入 `std::cout` 或 `std::ostringstream`。输出采用前序遍历，每层缩进两个空格。二元表达式先打印左子树，再打印右子树。块中的语句按源码顺序输出，尾表达式单独标为 `Tail`。

`gibc --ast examples/m1.1.gib` 先调用 [`gibc::parser::parse(tokens)`](../include/parser/parser.hpp) 构建整个程序树，成功后才打印。空程序只输出 `Program`。解析器复制名称、字面量和源码范围，返回的 AST 可以独立于 Token 列表使用。名称绑定、类型检查和入口签名检查留给语义分析。

### 语义分析

`gibc --check examples/m1.1.gib` 成功时无输出，退出码为 0。失败时报告首个错误的位置和原因，退出码为 1。词法和语法错误保留各自的阶段，语义错误使用 `Stage::Semantic`。

当前覆盖 M1.1 至 M6.1：入口仍要求无参数并返回 `()`；支持多函数、前向调用和递归、参数和返回类型、块作用域、可变性、控制流、字符串、容器、元组、记录、结构体、方法、枚举和模式匹配。所有函数签名先登记，再检查函数体；初始化式检查完成后才引入新绑定。复合类型使用 `TypeRef`，名义类型通过模块中的定义查找，避免递归类型形成所有权环。

在 M6 基础上，类型预览先汇集同一表达式内的结构约束，再补入整数字面量的默认类型，支持空容器、条件与匹配分支、嵌套元组/记录、块内绑定和方法结果之间的局部推断。预览不分配符号、不修改 AST；实际检查使用同一份内建方法签名规则。先前声明不会从后续语句反推类型，无法确定类型的表达式在进入 IR 前拒绝。提前退出路径不参与正常结果类型合并，不可达 break 不计作循环出口。

[控制流预览](../src/semantic/flow.cpp) 独立缓存节点的正常结束、break 和 continue 状态，严格表达式按实际求值顺序合并，循环消费自身的控制转移。类型预览先查询该摘要，因此声明初始化、赋值和嵌套构造中的退出同样能排除不可达尾值。方法的点调用与 `类型::方法(接收者, 参数)` 共用已登记的签名和实现。

M7.1 验收运行期对象回收，M8.1 通过内建 `input()` 驱动完整笔记命令循环。输入返回 `(bool, str)`，空行与 EOF 分别处理；M6.1 保留原有预置命令。当前仍以规范中的局部上下文推断为范围，不引入跨函数签名推断；对象管理与容器性能边界见[运行时说明](ir.md#运行时支持)。文件持久化、模块系统、泛型函数和并发未在本阶段引入。

在前端示例的基础上引入 [analyzer.hpp](../include/semantic/analyzer.hpp)，即可检查解析结果。

```cpp
auto program = parseExample();
const auto model = gibc::semantic::analyze(program);
```

每次调用创建独立的内部 `Analyzer`，持有[符号表](../include/semantic/symbol_table.hpp)，负责语义规则、AST 标注和统一的 `fail()` 诊断入口，并返回 [Model](../include/semantic/model.hpp)。模型借用 Program 内的函数节点，调用者须保证 Program 在模型使用期间存活。符号表只管理作用域、分配编号并存储和查找符号，不修改 AST 或生成诊断。`insert(name, kind, type, isMutable)` 从只读名字读取声明位置，返回符号引用及是否插入成功；同层重名不消耗编号。

名字从当前作用域逐层向外查找，同层不得重复声明。先检查初始化式，再登记新绑定，因此 `let x = x;` 不能引用它自己。作用域退出后不复用符号编号，符号引用和指针不能在其所属作用域退出后继续使用。

分析成功后，函数名与绑定名的 `Name::symbol` 保存声明编号，变量引用的 `VariableExpr::name.symbol` 指向相应声明，`Expr::inferredType` 保存表达式已知的值类型。表达式和语句的 `alwaysExits` 分别记录是否不能正常结束；已知值类型仍可用于检查提前退出表达式外层的字段、调用、模式及赋值目标。IR 根据退出标记终结不可达出口，不继续生成尾表达式。后续阶段只消费成功分析的 AST。分析失败时已写入的部分结果不保证完整。

### LLVM IR 生成

`gibc --ir examples/m6.1.gib` 在语义检查成功后调用 [ir::generate(model, out)](../include/ir/generator.hpp)。生成器读取语义模型与 AST 中的符号、类型和调用目标，先在内存中构建完整模块，再写入输出流。诊断只写入标准错误流；驱动检查输出写入和刷新失败。

[ModuleEmitter 与 FunctionEmitter](../src/ir/generator_impl.hpp) 分别管理模块常量、外部声明和各函数的指令。局部栈槽集中放在入口块，标量结果槽可由 `mem2reg` 提升，含句柄的槽保留可寻址根。二元运算先求左侧再求右侧，赋值先求右值再求目标位置；错误路径调用 `panic` 并以 `unreachable` 终结。`for-in` 在退出和返回时配对结束遍历，短路及提前返回只沿实际路径求值。根槽在函数入口注册，在所有正常返回路径退出帧；安全点回收仅发生在可见句柄均已保存之后。工具链命令见[验收说明](ir.md#工具链与验收)。

### 模块分工

公开头文件位于 [include/](../include/)，编译器实现位于 [src/](../src/)，C ABI 运行时位于 [runtime/](../runtime/)。通过外部 LLVM 工具校验、优化和编译，构建 GibCC 不依赖 LLVM 库。

`utils` 提供跨模块使用的类型和函数，不依赖 Lexer、Parser 或 AST。词法器和解析器共用 `decodeUtf8` 与 `decodeEscape`，分别负责跟踪源码位置和构造字面量。两个打印器共用 `writeEscaped`，由调用方选择输出风格。Token 保留原文中的引号和反斜杠，AST 则转义解码后的双引号和反斜杠，并用十六进制显示控制字符。

| 模块 | 主要文件 | 职责 |
| --- | --- | --- |
| 编译驱动 | [driver.hpp](../include/driver.hpp)、[driver.cpp](../src/driver.cpp) | 接收编译选项，读取源码，调度编译阶段并处理诊断 |
| [utils](../include/utils/) | [source.hpp](../include/utils/source.hpp) | 定义源码位置和范围 |
| [utils](../src/utils/) | [diagnostic.hpp](../include/utils/diagnostic.hpp)、[diagnostic.cpp](../src/utils/diagnostic.cpp) | 保存错误信息，按需格式化 |
| [utils](../src/utils/) | [utf8.hpp](../include/utils/utf8.hpp)、[utf8.cpp](../src/utils/utf8.cpp) | 校验 Unicode 标量，解码和编码 UTF-8 |
| [utils](../src/utils/) | [escape.hpp](../include/utils/escape.hpp)、[escape.cpp](../src/utils/escape.cpp) | 解码字面量转义，按打印风格转义文本 |
| [lexer](../src/lexer/) | [token.hpp](../include/lexer/token.hpp)、`token.cpp` | 定义 Token，提供类型名称和固定拼写查找 |
| [lexer](../src/lexer/) | [lexer.hpp](../include/lexer/lexer.hpp)、`lexer.cpp` | 跳过空白和行注释，识别名称与符号，分派扫描规则并构造 Token |
| [lexer](../src/lexer/) | [cursor.hpp](../include/lexer/cursor.hpp)、`cursor.cpp` | 持有源码，按字节前瞻，按 Unicode 标量前进，提供源码切片 |
| [lexer](../src/lexer/) | `number.cpp`、`literal.cpp` | 扫描数字与元组位置，检查字符、字符串和转义 |
| [lexer](../src/lexer/) | `printer.hpp/.cpp` | 排版 Token 表格，转义原文中的控制字符 |
| [parser](../src/parser/) | [parser.hpp](../include/parser/parser.hpp) | 声明公开的解析入口 |
| [parser](../src/parser/) | [parser_impl.hpp](../src/parser/parser_impl.hpp)、`parser.cpp` | 定义内部解析器，提供入口实现、Token 操作以及名称、路径和逗号列表规则 |
| [parser](../src/parser/) | `parser_item.cpp`、`parser_type.cpp` | 解析顶层项、方法、类型和变体载荷 |
| [parser](../src/parser/) | `parser_statement.cpp` | 区分块与字典，集中解析关键字语句、赋值、表达式语句和块尾表达式 |
| [parser](../src/parser/) | `parser_expression.cpp` | 按优先级、一元、后缀和基本表达式组织完整的表达式解析流程 |
| [parser](../src/parser/) | `parser_literal.cpp`、`parser_pattern.cpp` | 解码字面量和元组下标，解析模式 |
| [ast](../include/ast/) | `ast.hpp`、`node.hpp`、`visitor.hpp`、`printer.hpp`、`printer.cpp` | 定义带源码位置的节点，打印语法树 |
| [semantic](../src/semantic/) | `analyzer.cpp`、`expression.cpp`、`inference.cpp`、`flow.cpp`、`statement.cpp`、`type.cpp`、`symbol_table.cpp`、`model.hpp` | 管理作用域、结构约束、类型及控制流预览，检查函数、表达式、赋值、模式和控制流 |
| [ir](../src/ir/) | [generator.hpp](../include/ir/generator.hpp)、`generator.cpp`、`statement.cpp`、`expression.cpp` | 生成 LLVM IR 文本，管理栈槽、基本块、溢出检查和平台入口 |
| [runtime](../runtime/) | `runtime.h/.cpp`、`io.hpp/.cpp`、`panic.c` | 实现 C ABI、对象管理、容器和标准流；Windows 控制台使用 Unicode 宽字符接口，管道使用 UTF-8 |

### 构建与运行

按[首页](../README.md#构建与运行)的命令构建并运行[算术示例](../examples/m1.1.gib)。CLI11 的头文件随源码提供，采用 [BSD-3-Clause](../lib/CLI11/LICENSE) 许可，可离线构建。

使用 Visual Studio 等多配置生成器时，在仓库根目录执行以下命令。

```sh
cmake -S . -B build
cmake --build build --config Debug
./build/Debug/gibc.exe --tokens examples/m1.1.gib
./build/Debug/gibc.exe --ast examples/m1.1.gib
./build/Debug/gibc.exe --check examples/m1.1.gib
./build/Debug/gibc.exe --ir examples/m1.1.gib > m1.ll
```

## 实现顺序

1. 已按[词法规则](grammar.md#词法)实现 Token 和扫描器。Gibberish 只支持 `//` 行注释，`/*` 和 `*/` 中的符号分别按运算符扫描。
2. 已用递归下降解析器构建 AST，支持 [P0](mvp.md) 和[里程碑示例](../examples/)。
3. 已覆盖 M1 至 M6 的名称、类型和可变性检查。声明和迭代循环要求不可失败模式，`match` 不做穷尽性检查，运行时未匹配则 `panic`。
4. 已为 17 个里程碑直接生成 [LLVM IR](ir.md)。使用 `llvm-as`、verifier 和 `mem2reg` 检查、提升模块。
5. 使用 `python scripts/verify_completeness.py` 复核 M6、M7.1、回收根、类型组合及错误路径；也可用 `python scripts/verify_m6.py` 单独运行 M6 验收。两者均不依赖用户输出文案；命令及运行时限制见[验收说明](ir.md#工具链与验收)。
6. 使用 `python scripts/verify_spec.py --all` 运行规范组合场景与既有全部验收。59 项决议的实现及验收依据见[设计符合性核对](conformance.md)；第 08 项仍暂缓。

## 待定设计

[语法设计议程](decisions.md)中仅第 08 项暂缓。结构体构造和解构沿用 `Point { x, y }`，待有具体使用场景时再评估 `Point.{ x, y }`。控制流头部的构造表达式按[解析约定](grammar.md#解析约定)加括号。
