#include "runtime.h"

#include <cassert>
#include <cstdio>
#include <vector>

#include <windows.h>
#include <io.h>

int main(int argc, char **)
{
  if (argc > 1)
  {
    assert(CloseHandle(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stdin)))));
    gib_rt_input(nullptr);
    return 0;
  }
  const auto input = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
  const auto output = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                  OPEN_EXISTING, 0, nullptr);
  assert(input != INVALID_HANDLE_VALUE && output != INVALID_HANDLE_VALUE);
  assert(SetStdHandle(STD_INPUT_HANDLE, input) && SetStdHandle(STD_OUTPUT_HANDLE, output));
  assert(SetConsoleMode(input, ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT));
  assert(SetConsoleCP(437) && SetConsoleOutputCP(437));

  std::vector<INPUT_RECORD> events;
  for (const auto unit : L"中文\U0001f642\r\r尾行\r\x1a\r")
  {
    if (!unit)
      break;
    INPUT_RECORD event{};
    event.EventType = KEY_EVENT;
    event.Event.KeyEvent.bKeyDown = TRUE;
    event.Event.KeyEvent.wRepeatCount = 1;
    event.Event.KeyEvent.wVirtualKeyCode = unit == L'\r' ? VK_RETURN : 0;
    event.Event.KeyEvent.uChar.UnicodeChar = unit;
    events.push_back(event);
  }
  DWORD written;
  assert(WriteConsoleInputW(input, events.data(), static_cast<DWORD>(events.size()), &written));
  assert(written == events.size());

  auto *first = gib_rt_input(gib_rt_string("\xe6\x8f\x90\xe7\xa4\xba \xf0\x9f\x99\x82", 11));
  assert(gib_rt_uninteger(gib_rt_field(first, 0)) == 1);
  auto *line = gib_rt_field(first, 1);
  assert(gib_rt_length(line) == 3);
  assert(gib_rt_uninteger(gib_rt_get(line, gib_rt_integer(2, GIB_RT_I32))) == 0x1f642);
  auto *empty = gib_rt_input(nullptr);
  assert(gib_rt_uninteger(gib_rt_field(empty, 0)) == 1 && gib_rt_length(gib_rt_field(empty, 1)) == 0);
  auto *last = gib_rt_input(nullptr);
  assert(gib_rt_uninteger(gib_rt_field(last, 0)) == 1 && gib_rt_length(gib_rt_field(last, 1)) == 2);
  auto *end = gib_rt_input(nullptr);
  assert(gib_rt_uninteger(gib_rt_field(end, 0)) == 0);
  assert(gib_rt_uninteger(gib_rt_field(gib_rt_input(nullptr), 0)) == 0);
  assert(GetConsoleCP() == 437 && GetConsoleOutputCP() == 437);
  gib_rt_shutdown();
  CloseHandle(input);
  CloseHandle(output);
}
