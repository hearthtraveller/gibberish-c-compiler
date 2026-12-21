# 支持 M1.2 的可变绑定、赋值和块作用域

`--check` 和 `--ir` 支持单名 `var` 声明以及局部变量的普通赋值。赋值目标按最近的可见声明绑定，只有 `var` 可写，右值必须是同类型的 `i32`。复合赋值、字段与下标写入仍不支持。

每个块有独立的名称作用域。声明先检查初始化式，内层同名绑定可以用外层值初始化。退出块后恢复外层绑定。块的尾表达式给出块值，缺省为 `()`。作为语句的整数或单元表达式仍执行求值及溢出检查。IR 为每个声明分配独立入口栈槽，普通赋值在右值求值成功后写回目标的原槽。

命令行选项及分析、生成入口不变。直接使用符号表的代码调用 `SymbolTable::insert(name, kind, type, isMutable)` 时需显式给出第四个参数，函数和 `let` 传 `false`，`var` 传 `true`。仓库内消费者已同步更新。

## 验收

- `CCACHE_DISABLE=1 cmake --build build -j6`、`./build/gibc --check examples/m1.2.gib` 和 `./build/gibc --ir examples/m1.2.gib > .cache/m12/m12.ll` 成功。
- 用临时 C++ 程序链接 `build/libgibc_core.a`，执行 `.cache/m12/inspect`。两次分析同一棵 AST，均确认两个赋值目标指向同一个 `result`，两个 `x` 读取各自的声明，目标类型为 `i32`，内层块类型为 `()`。
- `python3 .cache/m12/verify.py` 对照改动前的构建。17 个示例的 5 种调用中，M1.2 的 `--check`、`--ir` 改为成功，另外 83 组退出码、标准输出和标准错误流是否为空保持一致。16 个语法合法但语义非法或超出范围的输入均在两种模式下失败，标准输出为空。
- LLVM 22.1.8 的 `llvm-as`、`opt -passes=verify -disable-output`、`opt -S -passes=mem2reg,verify` 和 `llc -filetype=obj` 通过。M1.2 生成 Windows x86-64 COFF 目标文件，未在 Windows 上链接运行。
- 在 x86-64 Linux 上使用 Clang 覆盖模块目标，分别以 `-O0` 和 `-O2` 链接 `runtime/panic.c`。11 份模块均符合预期。原示例静默返回 0，临时插桩测得写入顺序为 0、10、3、6、16，退出前 `result = 16`、外层 `x = 10`、内层槽保留 3。另验证多层与同级遮蔽、块尾取值、左右求值顺序、溢出不写回和 M1.1 回归。
- `clang-format --dry-run --Werror` 和 `git diff --check` 通过。临时验收程序仅放在忽略目录 `.cache/m12/`。

贡献者为 hassetorvalds，使用 Codex 协助。关联 PR 待补充。
