#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

// 错误码由 LLVM 错误分支和 C ABI 运行时共同使用。
_Noreturn void gib_panic(int32_t code)
{
  const char *message;
  switch (code)
  {
  case 1:
    message = "integer overflow";
    break;
  case 2:
    message = "division by zero";
    break;
  case 3:
    message = "index out of bounds or empty list";
    break;
  case 4:
    message = "missing dictionary key";
    break;
  case 5:
    message = "container size changed during iteration";
    break;
  case 6:
    message = "zero range step";
    break;
  case 7:
    message = "invalid format or UTF-8";
    break;
  case 8:
    message = "runtime allocation or operation failed";
    break;
  case 9:
    message = "output failed";
    break;
  case 10:
    message = "no matching arm";
    break;
  case 11:
    message = "scalar conversion out of range";
    break;
  case 12:
    message = "input failed";
    break;
  case 13:
    message = "invalid input encoding";
    break;
  default:
    message = "unknown error";
    break;
  }
  fprintf(stderr, "Gibberish runtime error: %s\n", message);
  exit(EXIT_FAILURE);
}
