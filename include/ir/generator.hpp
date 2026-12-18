#pragma once

#include "semantic/model.hpp"

#include <iosfwd>

namespace gibc::ir
{
  // 输入须通过语义分析。完整生成 LLVM IR 模块后再写入输出流。
  void generate(const semantic::Model &model, std::ostream &out);
}
