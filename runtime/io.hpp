#pragma once

#include <string>
#include <string_view>
#include <utility>

namespace gibc::runtime
{
  // 按行读取 Unicode 文本；布尔值为假仅表示正常输入结束。
  std::pair<bool, std::string> readLine();
  void write(std::string_view text, bool error = false);
}
