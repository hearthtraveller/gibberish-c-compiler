# 修复设计规范与实现的不一致

按设计决议核对静态语义、求值顺序、模式及运行时行为，修复组合场景中的差异。

## 行为与兼容性

- 方法可通过 `对象.方法(参数)` 或 `类型::方法(对象, 参数)` 调用，两种形式使用同一签名和实现；缺少接收者或接收者类型不匹配仍为编译错误。
- 类型预览使用独立、缓存的控制流摘要，严格表达式按求值顺序传播提前退出，循环消费自身 break/continue。声明初始化、赋值右侧和嵌套构造中的提前退出不再把不可达尾表达式纳入分支类型合并。
- 非正常结束与已知的值类型分别处理，保留接收者、字段、索引、匹配、迭代源及转换的类型信息。赋值目标求值中的提前退出会终止所在语句；IR 不再为已终止的循环语句继续生成尾表达式。
- `u32` 的 `-0` 模式按值 0 接受，其他越界负整数模式仍被拒绝。
- 新增 `scripts/verify_spec.py`，复用既有编译执行工具核对复杂组合及静态拒绝；`--all` 串行执行已有语义、回收与输入验收，不新增测试框架。
- 新增 `docs/conformance.md`，为全部 59 项设计决议记录实现和代表性验收依据；58 项已确定设计完成本轮核对，第 08 项保留暂缓。开发、IR 和决议文档同步入口与控制流标注约定。此记录不声称穷尽程序输入或平台，也不改变设计以缩减实现范围。

## 验收

- `cmake --build build --parallel 6`：通过。
- `python scripts/verify_spec.py --all`：通过规范专项及既有 M1～M8、语义、运行时错误、GC 安全点/根帧和输入验收，包含隐藏 Windows 控制台及分步交互。运行场景均经 LLVM 校验并在 `-O0`、`-O2` 下执行；支持回收的场景复核普通与强制回收模式。
- 独立 Clang Release 构建与安装：`cmake -S . -B .cache/spec-clang-build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release`、`cmake --build .cache/spec-clang-build --parallel 6`、`cmake --install .cache/spec-clang-build --prefix .cache/spec-install` 均通过。
- `python scripts/verify_spec.py --compiler .cache/spec-install/bin/gibc.exe --runtime .cache/spec-install/lib/libgib_runtime.a --work .cache/spec-installed-acceptance`：最终 23 个语义组合、8 个运行时错误路径在普通/强制回收及 `-O0`/`-O2` 下均通过；34 个静态错误分别通过 `--check`、`--ir` 拒绝且无部分输出。
- 核对矩阵编号与设计决议一致：59 项，无遗漏或额外编号。`git diff --check` 通过。

贡献者：Churk_Ben，Codex 协助。关联 PR：尚未创建。
