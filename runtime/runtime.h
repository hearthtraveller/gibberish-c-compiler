#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

  // 对象句柄只由运行时解读，标量在容器和格式化边界装箱。
  void *gib_rt_integer(int64_t value, int32_t kind);
  void *gib_rt_float(double value);
  int64_t gib_rt_uninteger(void *value);
  double gib_rt_unfloat(void *value);
  void *gib_rt_string(const char *bytes, int64_t length);
  void *gib_rt_concat(void *left, void *right);
  void *gib_rt_cast(void *value, int32_t kind);
  void *gib_rt_object(int32_t kind, int64_t tag, int32_t fields);
  void *gib_rt_field(void *object, int32_t index);
  void gib_rt_field_set(void *object, int32_t index, void *value);
  int64_t gib_rt_tag(void *object);
  void *gib_rt_get(void *object, void *key);
  void gib_rt_set(void *object, void *key, void *value);
  void *gib_rt_method(void *object, int32_t method, void *first, void *second);
  uint8_t gib_rt_equal(void *left, void *right);
  void gib_rt_iter_begin(void *object);
  void gib_rt_iter_end(void *object);
  int32_t gib_rt_length(void *object);
  void *gib_rt_iter_get(void *object, int32_t index);
  void *gib_rt_range(int64_t first, int64_t last, int64_t step, int32_t kind, uint8_t inclusive);
  void gib_rt_print(void *format, void *arguments, uint8_t error);
  // 当前采用进程级对象区域；退出时统一释放，包括共享和成环对象。
  void gib_rt_shutdown(void);

#ifdef __cplusplus
}
#endif
