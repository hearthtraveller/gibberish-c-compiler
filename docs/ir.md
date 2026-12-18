# LLVM IR 生成约定

[首页](../README.md) · [从 AST 到 IR](lowering.md) · [完整示例](lowering.md#完整示例)

GibCC 直接生成标准 LLVM IR 文本（`.ll`）。名称绑定、类型检查和语言语义的展开由 GibCC 负责，优化与机器码生成交给 LLVM，最后链接 Gibberish 运行时生成可执行程序。不维护另一套自定义指令集或 IR 解释器。

当前 `--ir` 覆盖 M1.1 至 M6.1 的 17 个功能里程碑，以及 M7.1 的运行期回收与 M8.1 的交互输入场景，包括函数与控制流、字符串与容器、记录与结构体、方法、枚举和模式匹配。生成的 `.ll` 通过外部工具校验和编译，GibCC 本身不链接 LLVM 库。本项目以 LLVM/Clang 19.1.x 为验证基线，使用 `ptr` 不透明指针；升级工具链时重新验证输出。

## 类型与表示

| Gibberish 类型                 | LLVM 表示                        | 约束                                                                 |
| ------------------------------ | -------------------------------- | -------------------------------------------------------------------- |
| `i32` / `u32`                  | `i32`                            | 符号信息由前端保存，用于选择比较、除法、扩展和溢出检测指令           |
| `i64`                          | `i64`                            | 保留 64 位有符号算术语义                                             |
| `f64`                          | `double`                         | 保留 NaN、正负零等行为，不默认开启 fast-math                         |
| `bool`                         | `i1`                             | 分支条件必须为 `i1`                                                  |
| `char`                         | `i32`                            | 内容必须是有效 Unicode 标量值                                        |
| `()`                           | 返回位置为 `void`，值位置为 `{}` | 单元值可作为参数、容器元素或复合值成员；不能用 `void` 存储           |
| 元组、记录                     | 按静态字段类型组成的 LLVM 聚合值 | 用 `insertvalue` 构造，`extractvalue` 读取；成员中的对象引用保持共享 |
| `str`、`list<T>`、`dict<K, V>` | 运行时对象的 `ptr`               | 前端仍保留完整类型；运行时操作需要相应元素与键的类型信息             |
| 普通结构体                     | 指向可变对象的 `ptr`             | 赋值和传参共享对象；字段布局由编译器与分配接口共同约定               |
| 枚举                           | 不可变运行时对象的 `ptr`          | 对象保存标签和装箱字段；只在标签匹配后读取相应载荷                 |

不把全部值统一成 8 字节槽。局部变量按实际 LLVM 类型分配；对象大小、对齐和指针宽度服从目标平台的数据布局。`ptr` 不携带语言类型，不能因为两个值都是 `ptr` 就允许互相赋值或调用同一容器操作。

`let`、`var`、字段可写性及模式是否必然匹配由语义分析检查。IR 生成只能接收已确定绑定和类型的程序，不能遇到未知类型时默认使用整数或指针。

## 模块、函数与基本块

模块包含目标配置、类型定义、全局常量、外部声明和函数定义。初始可执行目标为 Windows x86-64 MinGW；生成器需要与编译、链接运行时使用相同的目标配置，不混用 MinGW 与 MSVC 的运行时产物。布局由选定目标确定，不能复制其他平台的结构体偏移。

- 用户函数使用内部符号，与运行时和平台入口隔离。符号可按绑定编号生成，例如 `@gib.fn.3`；下文示例用可读名称。
- Gibberish 的 `fn main()` 生成返回 `void` 的语言入口。平台入口 `define i32 @main()` 调用它并返回 `0`；这不改变语言中 `main` 的签名。
- 每个基本块恰有一条末尾终结指令，如 `br`、`ret` 或 `unreachable`，其后不得继续追加指令。
- LLVM 临时值遵循 SSA，定义支配所有使用。可变局部量放入函数入口的 `alloca`，读写使用带类型的 `load`、`store`。
- 分支表达式可通过结果槽合并；只有正常到达汇合点的路径写槽。`mem2reg` 可把符合条件的栈槽提升为 SSA，并插入 `phi`。
- 字符串常量保存源码已解码的 UTF-8 字节及长度。LLVM 字节转义不复用源码转义；内嵌零字节不能被当成字符串结束。

## 算术与错误路径

| 语言操作           | LLVM 生成方式                                                                          |
| ------------------ | -------------------------------------------------------------------------------------- |
| 整数 `+`、`-`、`*` | `llvm.sadd/ssub/smul.with.overflow.*` 或对应无符号版本，提取结果和溢出位后分支         |
| 整数取负           | 带溢出检测的 `0 - x`；负整数字面量先按完整值检查范围                                   |
| 整数 `/`           | 检查除零及有符号最小值除以 `-1`，再执行 `sdiv` / `udiv`                                |
| 整数 `%`           | 检查除零；有符号最小值与 `-1` 的余数直接取 `0`，避免向 `srem` 传入溢出的除法组合       |
| 浮点算术           | `fadd`、`fsub`、`fmul`、`fdiv`、`frem`，不附加改变语言语义的优化标志                   |
| 数值比较           | 整数用 `icmp`，浮点相等用 `fcmp oeq`、不等用 `fcmp une`，大小比较采用有序谓词          |
| 布尔非             | `xor i1 %value, true`                                                                  |
| 标量转换           | 按源、目标类型选择扩展、截断和整数/浮点转换；先落实语言要求的范围与 Unicode 有效性检查 |

检查失败时调用不返回的运行时错误函数，再以 `unreachable` 结束基本块。不能把 `add nsw` 等标志当成溢出检查，也不能把语言中应报错的操作交给 LLVM 的未定义行为处理。对浮点转整数等尚未明确的边界行为，应先确定语言规则，再生成转换。

常量折叠必须保留错误发生的控制流路径：短路跳过的溢出不能提前报运行时错误。复合赋值只在运算成功后写回。普通 `add` 等指令仅用于已证明不会违反语言范围约束的情形。

## 运行时支持

字符串、容器、内存分配、内容比较、输出和 `panic` 通过普通 LLVM `call` 调用运行时。`list_push`、`dict_get` 等是运行时操作的职责描述，不是可写进 `.ll` 的 LLVM 指令。

运行时可以用 C/C++ 实现，对外采用明确的 C ABI。接口使用固定宽度整数、指针及显式长度；跨边界的布尔值可约定为 `uint8_t`，由前端在 `i1` 与 `i8` 间转换。不直接暴露 STL 对象、C++ 异常或未经 ABI 展开的 LLVM 聚合值。下面的完整示例只使用 `i32` 参数和 `void` 返回值。

运行时接口须保持以下行为：

- 字符串长度、索引和遍历按 Unicode 标量值，而非 UTF-8 字节；拼接、查找、分割和转换由运行时实现。
- 列表越界、空列表弹出、字典缺键和未命中的 `match` 调用 `panic`。
- 容器复制只复制外层，嵌套对象保留共享引用；字典的遍历、键列表和值列表保留插入顺序。
- 容器内容比较不能变成指针比较；递归比较带已访问对象对的集合。字典键的 NaN 与正负零等价规则与普通浮点比较分别处理。
- 列表、字典维护活跃遍历计数，改变长度或键集合前检查；退出路径按[遍历规则](lowering.md#遍历期间的修改检查)配对结束遍历。
- `print` / `error` 接收保留类型信息的参数，在调用路径上校验格式，写入相应输出流后正常返回。一般格式化调用不直接等同于 C 的 `printf`。
- `input` 调用 `gib_rt_input(prompt)`；提示为空句柄表示无提示。运行时返回装箱的 `(bool, str)`，生成器解箱为原生 LLVM 聚合值并保留字符串根。正常 EOF 不是运行时错误。
- 堆对象生命周期由 Gibberish 运行时管理，返回后仍被引用的对象不能放在当前函数栈上。标记清扫回收器按根追踪共享和循环引用。

当前 [runtime/runtime.h](../runtime/runtime.h) 定义 C ABI，[runtime/runtime.cpp](../runtime/runtime.cpp) 用 C++17 实现字符串、容器、格式化、遍历和内容比较。容器与结构体字段使用运行时句柄；标量、元组和记录只在运行时边界装箱、返回后按静态类型解箱，不把 C++ 对象布局暴露给 IR。C++ 分配异常在边界内转换为 `panic`。

字典使用顺序条目表和哈希桶索引，保持插入顺序和键等价关系。查找先定位哈希桶，再比较候选键；复合键递归哈希，NaN 和正负零按键规则归一化。删除条目后重建位置索引，删除仍为线性操作。字符串使用 UTF-8，长度与索引按标量值解码。

堆对象采用非移动的标记清扫回收。生成器为对象局部槽、元组和记录中的句柄成员及临时句柄登记根地址，所有根在登记前初始化为空；函数返回前退出根帧，返回值由调用方立即保存到根槽。循环及用户函数调用前设置回收安全点，运行时操作内部不触发回收。对象图用显式工作栈标记，无法从根到达的对象和循环引用均可清扫。

当前根保守保留到所属函数退出，循环复用同一组静态根槽；尚未按最后一次使用提前注销根。单次运行时操作内部的大量分配仍可能形成内存峰值。默认阈值按存活对象数调整；设置 `GIB_GC_STRESS=1` 可在每个安全点强制回收，用于复核根登记。正常退出时释放所有剩余对象。新增的根帧 ABI 要求重新生成 IR 并链接同版本运行时，不能用旧运行时链接新模块。

[runtime/panic.c](../runtime/panic.c) 提供 C11 函数 `_Noreturn void gib_panic(int32_t code)`。错误码覆盖整数溢出、除零、越界、缺键、遍历修改、零步长、格式错误、分配失败、输出失败、匹配失败和转换越界，均报告到标准错误并失败退出。浮点转整数先截断，非有限值或超出目标范围时 `panic`；转字符额外检查 Unicode 标量有效性。

## 工具链与验收

### 编译 M1.1

在仓库根目录生成和校验模块。以下链接命令需要 Clang 和对应的 MinGW 头文件、库与链接器。

```sh
./build/gibc --ir examples/m1.1.gib > m1.ll
llvm-as m1.ll -o m1.bc
opt -passes=verify -disable-output m1.bc
opt -S -passes=mem2reg,verify m1.bc -o m1.opt.ll
clang --target=x86_64-w64-windows-gnu -O0 m1.ll runtime/panic.c -o m1.exe
clang --target=x86_64-w64-windows-gnu -O2 m1.opt.ll runtime/panic.c -o m1-opt.exe
```

两个程序都应静默退出，退出码为 0。将输入换成 `fn main() { let x = 2147483647 + 1; }` 后，生成与校验仍应成功，执行时报告溢出并以非零状态退出。使用安装后的编译器时，运行时源码位于安装前缀下的 `share/gibc/runtime/panic.c`。

在 x86-64 Linux 上可用 `clang -O0 m1.ll runtime/panic.c -o m1` 做本机验证。Clang 会提示用宿主目标覆盖模块的 Windows 目标。此时要从 IR 重新编译，不能链接 Windows 目标文件。

### 编译 M6.1 与验收功能里程碑

完整运行时由 CMake 构建为 `build/libgib_runtime.a`，使用与库一致的 MinGW C++ 工具链链接。在仓库根目录的 PowerShell 中执行：

```powershell
cmake -S . -B build
cmake --build build --parallel 6
.\build\gibc.exe --ir .\examples\m6.1.gib |
    Set-Content -Encoding ascii .\build\m6.ll
clang++ --target=x86_64-w64-windows-gnu -O2 `
    .\build\m6.ll .\build\libgib_runtime.a -o .\build\m6.exe
.\build\m6.exe
```

使用安装版本时，静态库位于安装前缀的 `lib/`，C ABI 头文件位于 `include/gibc/`。完整模块使用该库链接，不再额外链接 `panic.c`，以免重复定义。

```powershell
python scripts/verify_m6.py
```

验收脚本需要 Python、LLVM 的 `llvm-as`、`opt` 和 Clang++。它在 `.cache/m6-acceptance/` 生成验收输入及工具产物，分别以 `-O0` 和 `-O2` 编译运行，断言实际状态和退出码，不匹配用户输出或错误文案，也不把临时变量名称或 IR 排版作为断言。脚本不参与普通构建，不引入测试框架。

### 运行期回收与语义完善验收

```powershell
python scripts/verify_completeness.py
```

脚本先以强制回收模式复核 M6，再在普通和强制回收模式下验证新的类型约束、提前返回和字典索引场景。M7.1 反复分配临时字符串与不可达环 20000 次，在普通模式检查安全点的存活对象数不超过 2048，在强制模式检查不超过 200；两种模式均分别执行 `-O0` 与 `-O2`。独立 C ABI 程序检查嵌套根帧、部分构造对象和 10000 个不可达环的实际回收数量。

只复核原有 M6 场景时，也可执行 `python scripts/verify_m6.py --gc-stress`。M7.1 的生成与链接沿用上节命令，将输入换为 `examples/m7.1.gib` 即可。

### 规范符合性验收

```powershell
python scripts/verify_spec.py --all
```

专项覆盖方法限定调用、提前退出与类型推断、模式、值共享、求值顺序等复杂组合，并检查静态拒绝。正常程序与运行时错误均在普通和强制回收、`-O0` 和 `-O2` 下执行；`--all` 继续运行上述语义与回收验收，以及下节的输入验收。逐项范围和限制见[设计符合性核对](conformance.md)。

### 交互式笔记本 M8.1

原 M6.1 保留预置命令；M8.1 从标准输入逐行处理命令，空行跳过，无效命令报告后继续，`quit` 或 EOF 正常退出。笔记仅保存在本次会话，`export` 把 Markdown 写入标准输出。

```powershell
.\build\gibc.exe --ir .\examples\m8.1.gib |
    Set-Content -Encoding ascii .\build\m8.ll
clang++ --target=x86_64-w64-windows-gnu -O2 `
    .\build\m8.ll .\build\libgib_runtime.a -o .\build\m8.exe
.\build\m8.exe
```

```text
add|学习计划|阅读编译原理|学习,编程
list
find|编译
stats
export
quit
```

使用 `help` 查看完整命令。Windows 控制台通过 [ReadConsoleW](https://learn.microsoft.com/en-us/windows/console/readconsole) 和 [WriteConsoleW](https://learn.microsoft.com/en-us/windows/console/writeconsole) 读写 Unicode，不修改控制台代码页；重定向与管道使用 UTF-8，提示输出会在阻塞读取前刷新。

```powershell
python scripts/verify_input.py
```

输入验收覆盖普通和强制回收、`-O0` 和 `-O2`、CR/LF/CRLF、空行与 EOF、最后一行无换行、长行、非法编码及读取失败。分步交互检查在发送输入前已得到输出，M8.1 断言实际笔记状态；Windows 另在独立隐藏控制台中检查中文、emoji 和 Ctrl+Z，不断言展示文案。

### 复核手写的循环示例

可将[完整示例](lowering.md#完整示例)中的 LLVM 和 C 代码分别保存为 `program.ll` 与 `runtime.c`，在具备 MinGW 链接环境的 LLVM 19.1.x 下执行：

```sh
llvm-as program.ll -o program.bc
opt -passes=verify -disable-output program.bc
opt -S -passes=mem2reg,verify program.bc -o program.opt.ll
clang --target=x86_64-w64-windows-gnu -O0 program.ll runtime.c runtime/panic.c -o program.exe
clang --target=x86_64-w64-windows-gnu -O2 program.opt.ll runtime.c runtime/panic.c -o program-opt.exe
```

两个程序都应输出 `10` 并正常退出。这些命令验证手写的循环与函数调用参考；生成器输出同等语言行为的模块，但使用完整运行时。需要分开生成目标文件时，可使用 `llc -filetype=obj`，再交给同一目标的 Clang 驱动链接。

`--ir` 在内存中生成完整模块再交给 CLI 输出，诊断写入标准错误，编译失败时不发布残缺模块。Verifier 检查 LLVM 结构与类型正确性，语言结果仍需通过执行里程碑程序验证，不能比较固定临时变量名称或优化后的指令排版。

规范参考：[LLVM 19.1 LangRef](https://releases.llvm.org/19.1.0/docs/LangRef.html)、[不透明指针](https://releases.llvm.org/19.1.0/docs/OpaquePointers.html)、[可变变量与 mem2reg](https://llvm.org/docs/tutorial/MyFirstLanguageFrontend/LangImpl07.html)。
