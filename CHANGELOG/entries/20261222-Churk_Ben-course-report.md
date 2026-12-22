# 编写 GibCC 编译原理综合实践报告

按[课程要求](../../docs/编译原理综合实践要求.docx)整理[课设报告](../../docs/GibCC编译原理综合实践报告.docx)。以 M2.2 偶数求和为主例，展示构建环境、各阶段命令与截图、LLVM 校验和执行结果，并说明参考代码、成员分工与 AI 辅助方式。仓库版首页列出 Git 账号与代表提交，含姓名和学号的本地提交版位于 `docs/课设提交/`，该目录不纳入版本控制。编译器、运行时和接口均未改变，无需迁移。

首页与文末参考资料均链接到 [GibCC 仓库](https://github.com/hearthtraveller/gibberish-c-compiler)，首页脚注解释 Gibberish 的词义。两版同步小组补充的 Fedora 44 x64 与 macOS 27 验证记录，复现命令仍以 Windows 为例。

## 验收

- Windows 11 x64 上运行 `cmake -S . -B build-report -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++` 和 `cmake --build build-report -j 6` 成功。
- 对 `examples/*.gib` 分别运行 `gibc --tokens` 与 `gibc --ast`，17 个文件全部成功，共 3653 个单词、2485 行语法树输出。
- M1.1、M1.2、M2.1、M2.2 的 `gibc --check`、`gibc --ir`、`llvm-as` 和 `opt -passes=verify,mem2reg,verify` 均通过。Clang 19.1.1 分别以 `-O0` 和 `-O2` 链接 `runtime/panic.c`，原始程序均返回 0。按报告第六节在临时 IR 副本中读取两个栈槽，两种配置下均依次得到 (14, 24)、(16, 10)、(7, 1)、(11, 30)。
- 使用 Word 导出 PDF，逐页检查 8 页灰度排版、8 张黑底白字圆角终端截图与首页脚注。核对两版的 5 个外部链接，首页和第 8 页均指向新仓库。用 `gh repo view hearthtraveller/gibberish-c-compiler` 确认仓库名，`git ls-remote origin HEAD` 返回报告所用的 `d3402a7`。

贡献者为 Churk_Ben，使用 Codex 协助。关联 PR 待补充。
