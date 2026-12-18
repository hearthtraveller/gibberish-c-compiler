# 添加按行输入与交互式笔记本 M8.1

新增内建 `input()` / `input(prompt: str)`，在 M6.1 的笔记功能基础上提供交互式 M8.1。

## 行为与兼容性

- 返回 `(bool, str)`：成功读到一行时为 `(true, 内容)`，正常 EOF 为 `(false, "")`。空行与 EOF 可区分，末尾没有换行的最后一行仍有效；去掉 LF、CRLF 或 CR 行结束符。
- 提示文字原样写入标准输出，不加换行，不解释格式占位符；读取前刷新输出。读取失败与非法输入编码分别触发运行时错误。
- Windows 控制台使用 Unicode 宽字符接口，重定向与管道使用 UTF-8 字节；`print` / `error` 与输入提示共用输出实现。新 IR 的输入调用需要配套链接更新后的运行时。
- 保留原 M6.1，交互版本独立保存为 `examples/m8.1.gib`。笔记只保存在本次会话，输入 `quit` 或结束标准输入时正常退出。
- `input` 与 `print`、`error` 一样为内建名称，不再允许定义同名顶层函数。管道输出为 UTF-8 字节和 LF 换行；Windows 控制台不修改现有输入输出代码页。

## 验收

- `cmake --build build --parallel 6`：通过。
- `python scripts/verify_input.py` 首轮通过普通与强制回收下的输入、EOF、末尾无换行、CR/LF/CRLF、Unicode/NUL、长行、跨回收保留和 M8.1 状态验收；另验证提示刷新后才送入下一行的分步交互，以及独立隐藏 Windows 控制台中的中文、emoji、空行、Ctrl+Z 与代码页保持。
- 完整 `python scripts/verify_input.py`：普通与强制回收下、`-O0` 与 `-O2` 共 60 次模块执行、4 次分步交互均通过；4 个静态错误在两种检查模式下共 8 次被拒绝且无部分 IR 输出。独立隐藏控制台验证与关闭输入句柄后的读取失败验证均通过，读取失败返回 1。
- `python scripts/verify_completeness.py`：原有全部阶段回归通过，含 218 次程序执行、60 次静态拒绝和 C ABI 回收验收。原 `examples/m6.1.gib` 无差异。
- 新目录 `.cache/input-clang-build` 使用 Clang/Clang++ 19.1.1 构建 Release 并安装至 `.cache/input-install`：通过。安装的编译器与运行时在强制回收下、`-O0` 与 `-O2` 执行 M8.1 命令流，最终笔记状态正确；安装版运行时也通过实际 Windows 控制台与读取失败验证。
- `build/m8.exe` 已生成。自有 C/C++ 文件的 `clang-format --dry-run --Werror`、`git diff --check` 和 Python 语法检查通过。辅助产物位于忽略目录 `.cache/` 和 `build/`。

贡献者：Churk_Ben，Codex 协助。关联 PR：尚未创建。
