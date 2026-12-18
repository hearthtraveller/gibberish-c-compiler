#pragma once

#include "semantic/model.hpp"

namespace gibc::semantic
{
  // 成功时写入声明、引用的符号编号和表达式类型。诊断抛出后不能使用部分分析结果。
  Model analyze(ast::Program &program);
}
