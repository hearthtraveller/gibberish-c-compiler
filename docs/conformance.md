# 设计符合性核对

本页把 [设计决议](decisions.md) 与实现和验收入口对应起来。状态“通过”表示已核对实现，并通过列出的代表性场景；它不表示穷尽所有程序、数据与平台。设计决议中的勾选仍只表示设计已确定。

此次核对针对 Windows x86-64 MinGW，使用 LLVM/Clang 19.1.1。第 08 项继续按原决议暂缓，不以变更设计来迁就实现。模块、泛型函数、并发等规范明确排除的能力不计作待实现功能。

## 验收入口

```powershell
cmake --build build --parallel 6
python scripts/verify_spec.py --all
```

专项脚本 [verify_spec.py](../scripts/verify_spec.py) 检查复杂语义组合及静态拒绝，并分别在普通和强制回收下编译运行 `-O0`、`-O2`。`--all` 复用既有 [verify_completeness.py](../scripts/verify_completeness.py) 和 [verify_input.py](../scripts/verify_input.py)，前者包含 [verify_m6.py](../scripts/verify_m6.py) 的既有场景。只运行专项可省略 `--all`。

下表用 S 表示 `verify_spec.py`，C 表示 `verify_completeness.py`，V 表示 `verify_m6.py`，I 表示 `verify_input.py`。名称对应脚本中的场景键；编译错误只检查失败状态与无部分输出，运行场景检查实际数据和退出码，不匹配展示文案或 IR 排版。

## 逐项记录

| 决议 | 核对内容 | 验收依据 | 状态 |
| --- | --- | --- | --- |
| 01 | 块尾值与缺省单元值 | S `branch_values` | 通过 |
| 02 | 字典与块区分，空字典 `{:}` | S `branch_values`、`local_context` | 通过 |
| 03 | 条件为 bool，正常路径结果统一，隐含空 else | S `branch_values`、`conditional_types`、`implicit_else` | 通过 |
| 04 | if/elif/else，拒绝三元语法 | S `branch_values`、`ternary` | 通过 |
| 05 | match 只求值一次，提前退出不参与结果统一 | S `match_evaluation`、`typed_exits` | 通过 |
| 06 | match 分支使用表达式与逗号 | S `variant_shapes`、`missing_arm_comma` | 通过 |
| 07 | 尾表达式、显式返回与正常路径返回类型 | S `initializer_exits`、`construction_exits`、`loop_exits`；V `missing_return` | 通过 |
| 08 | 构造语法备选方案 | 保留现行 `Point { x, y }` | 暂缓 |
| 09a | 单元素元组与逗号 | S `unit_and_empty_record` | 通过 |
| 09b | 各类非空逗号列表允许尾随逗号 | S `trailing_commas`、`lexical_forms` | 通过 |
| 10a | 枚举变体完整限定名 | S `variant_shapes`、`enum_unqualified` | 通过 |
| 10b | 裸名字绑定、遮蔽、通配符与同模式重名 | S `pattern_bindings`、`duplicate_nested_binding` | 通过 |
| 11 | 声明和迭代解构须不可失败，只有 var 可重新绑定 | S `pattern_bindings`、`refutable_for`；V `refutable_binding` | 通过 |
| 12 | 不支持或模式 | S `or_pattern` | 通过 |
| 13 | 枚举字段仅通过模式读取 | S `variant_direct_field`、`shallow_values` | 通过 |
| 14a | match 不要求编译期穷尽 | S `nonexhaustive_match` | 通过 |
| 14b | 未命中、守卫均失败和空 match 均 panic | S `guard_miss`、`discarded_match`、`empty_match` | 通过 |
| 15a | 负数字面量模式及按目标类型的范围检查 | S `numeric_patterns`、`negative_unsigned_pattern` | 通过 |
| 15b | 零字段变体、单元值字段 | S `variant_shapes` | 通过 |
| 15c | 固定字段记录与动态键字典 | S `branch_values`、`shallow_values` | 通过 |
| 15d | 记录、空记录和嵌套竖线 | S `variant_shapes`、`unit_and_empty_record` | 通过 |
| 15e | 具名变体与空记录变体 | S `variant_shapes`、`trailing_commas` | 通过 |
| 15f | 单字段变体强制逗号，普通调用可省略 | S `variant_shapes`、`variant_no_comma`、`qualified_methods` | 通过 |
| 16 | while、loop、for-in，循环退出和继续 | S `loop_exits`、`format_control`；V `m2.2` | 通过 |
| 17a、17b | 区间端点与冒号步长，依次各求值一次 | S `ranges` | 通过 |
| 17c | 步长方向、闭区间及静态/动态零步长 | S `ranges`、`zero_step`；V `zero_step` | 通过 |
| 17d | 区间产生独立可变列表 | S `ranges` | 通过 |
| 18a | 字符串按 Unicode 标量遍历 | V `unicode_and_nul`；I `unicode_nul` | 通过 |
| 18b | 字典每轮产生键值元组，可直接接收或解构 | S `live_iteration`；V `m4.2` | 通过 |
| 18c | 元组与记录不能直接遍历 | S `tuple_iteration`、`record_iteration` | 通过 |
| 19a | keys/values 返回独立外层列表，内层引用共享 | S `shallow_values` | 通过 |
| 19b | 插入、更新、删除重插和复制的顺序 | V `dictionary_order`；C `hash_resize` | 通过 |
| 20a | 遍历期间禁止经别名或函数增删列表元素和字典键 | S `alias_list_mutation`、`alias_dict_mutation`；V `active_nested` | 通过 |
| 20b | 可替换已有元素，之后的轮次读取最新值 | S `live_iteration`；V `live_iteration` | 通过 |
| 21 | Unicode 标量长度、索引、遍历与越界 | V `unicode_and_nul`、`unicode_index`；I `unicode_nul` | 通过 |
| 22a | 同类型值按内容递归比较，包括嵌套 NaN | S `content_comparison`、`shallow_values` | 通过 |
| 22b | 字典相等忽略顺序、按键匹配值 | S `content_comparison`；V `dictionary_order` | 通过 |
| 22c | 对象对去重，循环形状和共享方式不决定相等性 | S `content_comparison`；V `cycles` | 通过 |
| 22d-1 | 字典键递归不可变，枚举检查所有变体 | S `mutable_nested_key`、`mutable_enum_key` | 通过 |
| 22d-2 | NaN/正负零的键等价与普通浮点相等分离 | S `structural_keys`、`content_comparison`；V `nan_keys` | 通过 |
| 23a | 普通参数不可重绑，var 参数可重绑 | S `qualified_methods`、`parameter_mutation`；V `mutable_parameters` | 通过 |
| 23b | self 与 var self；重绑不替换调用方对象 | S `qualified_methods`、`immutable_receiver` | 通过 |
| 24a | 元组/记录/枚举浅不可变，嵌套对象共享 | S `shallow_values`、`record_field_mutation`；V `tuple_write` | 通过 |
| 24b | clone/keys/values 浅复制 | S `shallow_values`；V `shallow_clone` | 通过 |
| 25 | const 保留但拒绝声明 | S `const_declaration` | 通过 |
| 26a | 按最终位置检查字段和索引可写性 | S `assignment_order`、`target_exits`；V `tuple_write`、`string_write` | 通过 |
| 26b | 先右值，后接收者与下标，复合赋值只定位一次 | S `assignment_order`；V `assignment_order` | 通过 |
| 27 | 局部上下文推断、空容器与整数字面量 | S `local_context`、`unknown_empty`、`literal_overflow`；C `nested_constraints` | 通过 |
| 28 | 整数溢出 panic，区间越过终点正常结束 | S `ranges`、`unsigned_negation`；V 加减乘/取负/除法溢出场景 | 通过 |
| 29a | print/error 正常返回，分别写标准流 | S `format_control`；V `m5.2` | 通过 |
| 29b | 动态及字面量格式仅在执行调用时检查 | S `format_control`、`runtime_format`；V 格式错误场景 | 通过 |
| 29c | input 提示、EOF、编码和读失败 | I 输入、分步交互、Windows 控制台及读取失败验收 | 通过 |
| 30 | 当前无内建 Option/Result，缺键、越界与空 pop 报错 | S `variant_shapes`；V `missing_key`、`upper_index`、`empty_pop` | 通过 |
| 31 | 十进制元组位置与连续访问 | S `lexical_forms`、`hex_tuple_index` | 通过 |
| 32 | 类型结束符可紧邻赋值，表达式比较不受影响 | S `lexical_forms`；V 比较和循环场景 | 通过 |
| 33a | 数字段内分隔符与非法连续分隔符 | S `lexical_forms`、`bad_separator` | 通过 |
| 33b | 合法转义、标量检查、拒绝未知转义 | S `lexical_forms`、`bad_escape`、`bad_unicode_scalar` | 通过 |
| 34 | 比较同级且不可连续，包括混合连写 | S `chained_comparison`；正常场景中的分组和逻辑连接 | 通过 |

## 本轮修复

- 文档约定的 `Type::method(receiver, args)` 与点调用共用签名和函数体，缺失或错误类型的接收者仍被拒绝。
- 控制流预览统一处理初始化、赋值、构造、调用、循环、匹配及其组合，不把不可达尾值纳入正常结果类型合并。
- 已知值类型与是否正常结束分别保存；提前退出的接收者、索引、匹配和迭代源仍可检查其字段或解构形状。
- 不再为已确定不会正常结束的循环继续生成尾表达式；保留必要的不可达出口终结。
- 无符号 `-0` 模式与值 0 一致，其他负数仍按范围拒绝。

## 范围与后续

本轮不改变语言设计以缩减实现范围。第 08 项仍暂缓；运行时仍保守保留根至函数退出，字典删除仍重建索引。这些限制见 [运行时约定](ir.md#运行时支持)。其他平台、所有资源耗尽情况和穷尽所有表达式组合均不属于本次有限验收的证明范围。
