#include "io.hpp"

#include "utils/utf8.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdint>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#endif

extern "C" [[noreturn]] void gib_panic(int32_t code);

namespace gibc::runtime
{
  namespace
  {
    struct LineReader
    {
      bool skipLf = false;
      bool ended = false;

      template <class Char, class Read> std::pair<bool, std::basic_string<Char>> read(Read next, bool console = false)
      {
        std::basic_string<Char> line;
        if (ended)
          return {false, {}};
        for (;;)
        {
          const auto value = next();
          if (value == EOF || (console && value == 0x1a && line.empty()))
          {
            ended = true;
            return {!line.empty(), std::move(line)};
          }
          if (skipLf)
          {
            skipLf = false;
            if (value == '\n')
              continue;
          }
          if (value == '\r')
          {
            skipLf = true;
            return {true, std::move(line)};
          }
          if (value == '\n')
            return {true, std::move(line)};
          line.push_back(static_cast<Char>(value));
        }
      }
    };

#ifdef _WIN32
    bool consoleHandle(HANDLE handle)
    {
      DWORD mode;
      return GetConsoleMode(handle, &mode) != 0;
    }
    void binaryMode(FILE *stream, int code)
    {
      if (_setmode(_fileno(stream), _O_BINARY) == -1)
        gib_panic(code);
    }
    void consoleWrite(HANDLE handle, std::string_view text)
    {
      while (!text.empty())
      {
        auto count = std::min<std::size_t>(text.size(), 16384);
        while (count < text.size() && (static_cast<unsigned char>(text[count]) & 0xc0) == 0x80)
          --count;
        const auto size =
          MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(count), nullptr, 0);
        if (size == 0)
          gib_panic(9);
        std::wstring wide(size, L'\0');
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(count), wide.data(),
                                size) != size)
          gib_panic(9);
        std::size_t position = 0;
        while (position < wide.size())
        {
          DWORD written;
          if (!WriteConsoleW(handle, wide.data() + position, static_cast<DWORD>(wide.size() - position), &written,
                             nullptr) ||
              written == 0)
            gib_panic(9);
          position += written;
        }
        text.remove_prefix(count);
      }
    }
    std::pair<bool, std::string> consoleRead(HANDLE handle)
    {
      static LineReader reader;
      static wchar_t buffer[256];
      static DWORD count = 0, position = 0;
      auto next = [&]() -> int
      {
        if (position == count)
        {
          if (!ReadConsoleW(handle, buffer, 256, &count, nullptr))
            gib_panic(12);
          position = 0;
          if (count == 0)
            return EOF;
        }
        return buffer[position++];
      };
      auto [present, line] = reader.read<wchar_t>(next, true);
      if (line.empty())
        return {present, {}};
      if (line.size() > static_cast<std::size_t>(INT32_MAX))
        gib_panic(8);
      const auto size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, line.data(), static_cast<int>(line.size()),
                                            nullptr, 0, nullptr, nullptr);
      if (size == 0)
        gib_panic(13);
      std::string bytes(size, '\0');
      if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, line.data(), static_cast<int>(line.size()), bytes.data(),
                              size, nullptr, nullptr) != size)
        gib_panic(13);
      return {present, std::move(bytes)};
    }
#endif
  }

  void write(std::string_view text, bool error)
  {
    auto *stream = error ? stderr : stdout;
#ifdef _WIN32
    const auto handle = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    if (consoleHandle(handle))
    {
      if (std::fflush(stream) != 0)
        gib_panic(9);
      consoleWrite(handle, text);
      return;
    }
    static bool configured[2] = {};
    if (!configured[error])
    {
      if (std::fflush(stream) != 0)
        gib_panic(9);
      binaryMode(stream, 9);
      configured[error] = true;
    }
#endif
    if ((!text.empty() && std::fwrite(text.data(), 1, text.size(), stream) != text.size()) || std::fflush(stream) != 0)
      gib_panic(9);
  }

  std::pair<bool, std::string> readLine()
  {
#ifdef _WIN32
    const auto handle = GetStdHandle(STD_INPUT_HANDLE);
    if (consoleHandle(handle))
      return consoleRead(handle);
    static const bool configured = []
    {
      binaryMode(stdin, 12);
      return true;
    }();
    (void)configured;
#endif
    static LineReader reader;
    auto result = reader.read<char>(
      []
      {
        const auto value = std::fgetc(stdin);
        if (value == EOF && std::ferror(stdin))
          gib_panic(12);
        return value;
      });
    auto remaining = std::string_view(result.second);
    while (!remaining.empty())
    {
      const auto scalar = decodeUtf8(remaining);
      if (scalar.error)
        gib_panic(13);
      remaining.remove_prefix(scalar.width);
    }
    return result;
  }
}
