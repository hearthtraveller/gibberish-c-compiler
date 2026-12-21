#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

// 与 LLVM 模块的 gib_panic(i32) 约定一致，1 表示整数溢出，2 表示除数为零。
_Noreturn void gib_panic(int32_t code)
{
  if (code == 1)
    fputs("Gibberish runtime error: integer overflow\n", stderr);
  else if (code == 2)
    fputs("Gibberish runtime error: division by zero\n", stderr);
  else
    fputs("Gibberish runtime error\n", stderr);
  exit(EXIT_FAILURE);
}
