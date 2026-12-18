#include "runtime.h"

#include <cassert>
#include <cstdlib>

int main()
{
  // 强制安全点回收，验证根帧和成环对象的生存期。
  assert(std::getenv("GIB_GC_STRESS"));
  const auto frame = gib_rt_frame_enter();
  void *parent = gib_rt_object(GIB_RT_STRUCT, 1, 2);
  gib_rt_root(&parent);
  auto *child = gib_rt_object(GIB_RT_LIST, 0, 0);
  gib_rt_field_set(parent, 0, child);
  gib_rt_method(child, GIB_RT_PUSH, parent, nullptr);
  gib_rt_collect();
  assert(gib_rt_live_objects() == 2);
  assert(gib_rt_field(parent, 0) == child);
  assert(gib_rt_get(child, gib_rt_integer(0, GIB_RT_I32)) == parent);

  const auto nested = gib_rt_frame_enter();
  void *temporary = gib_rt_string("live", 4);
  gib_rt_root(&temporary);
  gib_rt_collect();
  assert(gib_rt_live_objects() == 3);
  gib_rt_frame_leave(nested);
  gib_rt_collect();
  assert(gib_rt_live_objects() == 2);

  parent = nullptr;
  gib_rt_collect();
  assert(gib_rt_live_objects() == 0);
  for (int i = 0; i < 10000; ++i)
  {
    auto *cycle = gib_rt_object(GIB_RT_STRUCT, 1, 1);
    gib_rt_field_set(cycle, 0, cycle);
    gib_rt_collect();
    assert(gib_rt_live_objects() == 0);
  }
  gib_rt_frame_leave(frame);
  assert(gib_rt_frame_enter() == 0);
  gib_rt_shutdown();
}
