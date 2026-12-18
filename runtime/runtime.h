#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

  enum GibRuntimeKind
  {
    GIB_RT_I32,
    GIB_RT_U32,
    GIB_RT_I64,
    GIB_RT_F64,
    GIB_RT_BOOL,
    GIB_RT_CHAR,
    GIB_RT_STR,
    GIB_RT_UNIT,
    GIB_RT_LIST,
    GIB_RT_DICT,
    GIB_RT_TUPLE,
    GIB_RT_RECORD,
    GIB_RT_STRUCT,
    GIB_RT_ENUM
  };

  enum GibRuntimeMethod
  {
    GIB_RT_LEN,
    GIB_RT_CONTAINS,
    GIB_RT_SPLIT,
    GIB_RT_PUSH,
    GIB_RT_POP,
    GIB_RT_INSERT,
    GIB_RT_REMOVE,
    GIB_RT_CLONE,
    GIB_RT_KEYS,
    GIB_RT_VALUES,
    GIB_RT_TO_STR,
    GIB_RT_SQRT,
    GIB_RT_ABS,
    GIB_RT_FLOOR,
    GIB_RT_CEIL,
    GIB_RT_POW
  };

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
  // 返回装箱的 (bool, str)，prompt 为空句柄时不显示提示。
  void *gib_rt_input(void *prompt);
  // 根地址必须在对应帧退出前有效；只有显式安全点可以触发回收。
  int64_t gib_rt_frame_enter(void);
  void gib_rt_root(void **address);
  void gib_rt_frame_leave(int64_t frame);
  void gib_rt_collect(void);
  int64_t gib_rt_live_objects(void);
  // 正常结束时释放根表和剩余对象。
  void gib_rt_shutdown(void);

#ifdef __cplusplus
}
#endif
