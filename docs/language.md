# Gibberish 语言指南

[首页](../README.md) · [EBNF 文法](grammar.md) · [IR 翻译规则](lowering.md)

本文介绍 Gibberish 的语法和语义。可以用 `gibc --tokens` 查看示例的分词结果，用 `gibc --ast` 查看语法树。`gibc --check` 和 `gibc --ir` 覆盖 M1.1 至 M6.1 的功能里程碑及 M7.1 的回收、M8.1 的交互输入场景，分别检查静态语义和生成 LLVM IR。生成可执行程序需要[外部工具链及运行时库](ir.md#工具链与验收)。里程碑通过不代表所有语义组合均已实现，实现边界见[开发指南](development.md#语义分析)。

## 第一个程序

程序入口是无参数、返回 `()` 的 `main` 函数。下面的求和程序遍历列表，把元素相加，预期输出 `6`。

```rust
fn sum_list(xs: list<i32>) -> i32 {
    var total: i32 = 0;
    for x in xs {
        total = total + x;
    }
    total
}

fn main() {
    let a = [1, 2, 3];
    let s = sum_list(a);
    print("{}", s);
}
```

可以在[完整翻译示例](lowering.md#完整示例)中查看整数累加循环对应的 LLVM IR；列表求和还需要容器运行时的读取与遍历支持。

一个源文件可包含结构体、枚举、`impl` 块和函数。仅支持 `//` 行注释，包括行尾注释。下文的局部声明和语句均为函数体片段。

## 变量与绑定

`let` 固定名字指向的值，`var` 允许重新赋值。两者都需要初始值。能否修改对象的内容取决于对象的类型。

```rust
let x = 5;              // 不可重新绑定
var y = 10;             // 可以重新绑定
y = 20;                 // 合法
// x = 6;               // 编译错误

let a = [1, 2, 3];      // a 不能再指向别的 list
a.push(4);              // 但 list 内容可以改（对象可变）
// a = [5];             // 错误：a 绑定不可变

var b = [1, 2, 3];
b = [5];                // 合法：b 绑定可变
b.push(6);              // 合法：list 内容可变
```

类型可以由初始值推断，也可以显式标注。空列表 `[]` 和空字典 `{:}` 需要能唯一确定类型的[上下文](#字面量的上下文类型)。单独的 `{}` 表示[空块](#块表达式)，值为 `()`。

```rust
let n: i32 = 5;         // 显式
let m = 5;              // 推断 i32
let s = "hello";        // 推断 str
let xs = [1, 2, 3];     // 推断 list<i32>
let empty: list<i32> = [];  // 标注提供元素类型
```

### 解构绑定

`let`、`var` 和 `for-in` 都可以用模式拆开元组、记录或结构体，也可以嵌套使用。声明中的类型标注写在整个模式之后。初始值只求值一次，即使用 `_` 忽略结果也会求值。

```rust
let (id, name): (i32, str) = (1001, "Alice");
var (width, height) = (100, 200);
width += 20;
height += 10;

// 使用下文定义的 Point
let p = Point { x: 3.0, y: 4.0 };
let (Point { x: left, y: _ }, label) = (p, "origin");
print("{} {}", label, left);  // origin 3
```

`x: left` 将字段 `x` 的值绑定到 `left`，`y: _` 忽略字段 `y`。写成 `Point { x, y }` 会绑定同名变量。一个声明中的所有名字都遵循同一个关键字，只有 `var` 允许重新赋值。`for-in` 循环变量和 `match` 分支绑定也都不能重新赋值。

声明和迭代循环只接受**不可失败模式**，即该类型的每个值都能匹配的模式。编译器按类型检查，即使眼前的值恰好能匹配，也不能在声明中用字面量筛选。需要按值筛选时使用 [`match`](#枚举与模式匹配)。

```rust
// let (0, y) = (0, 2);  // 错误，首个 i32 也可能是其他值
let pairs = [(0, 2), (1, 3)];
// for (0, y) in pairs {}  // 错误，循环模式可能失败
for pair in pairs {
    match pair {
        (0, y) => print("{}", y),
        _ => {},
    };
}
```

## 类型与容器

| 类型                     | 说明                | 可变   | 元素                 |
| ------------------------ | ------------------- | ------ | -------------------- |
| `i32` `u32` `i64`        | 有符号/无符号整数   | 不可变 | —                    |
| `f64`                    | 浮点                | 不可变 | —                    |
| `bool`                   | 布尔                | 不可变 | —                    |
| `char`                   | 一个 Unicode 标量值 | 不可变 | —                    |
| `str`                    | 字符串              | 不可变 | `char`               |
| `list<T>`                | 列表                | 可变   | 类型 `T`             |
| `dict<K, V>`             | 字典                | 可变   | 键 `K`、值 `V`       |
| `(T,)`、`(T1, T2, ...)`  | 元组                | 不可变 | 每个位置固定类型     |
| `\|id: i32, name: str\|` | 记录（record）      | 不可变 | 每个具名字段固定类型 |
| `S`（struct 名）         | 结构体              | 可变   | 字段类型固定         |
| `E`（enum 名）           | 枚举                | 不可变 | 变体类型固定         |
| `()`                     | 单元（无返回值）    | —      | —                    |

表中的 `T`、`K`、`V` 代表具体类型。类型参数仅用于内建容器，不能自行定义泛型函数。列表的元素类型一致，字典的键和值分别有固定类型，元组中每个位置的类型可以不同。

```rust
// 列表中的元素必须同类型
let xs = [1, 2, 3];              // list<i32>
let ys: list<str> = ["a", "b"];
xs.push(4);
let first = xs[0];               // i32

// 此处由声明提供空容器的类型
let empty: list<f64> = [];
let counts: dict<str, i32> = {:};

// 字典的键为 str，值为 i32
let d: dict<str, i32> = {"a": 1, "b": 2};
let v = d["a"];                  // i32
let has = d.contains("a");       // bool

// 元组按位置访问
let t: (i32, str, bool) = (1, "hello", true);
let n = t.0;                     // i32
let s = t.1;                     // str

// 嵌套
let grid: list<list<i32>> = [[1, 2], [3, 4]];
let cell = grid[0][1];           // i32

// 字面量类型推断
let pairs = [(1, "a"), (2, "b")];  // list<(i32, str)>
```

列表下标越界、读取不存在的字典键或对空列表调用 `pop()` 时触发运行时 `panic`。可以先用 `d.contains(k)` 检查键是否存在，或在 `xs.len() > 0` 时再调用 `xs.pop()`。列表和字典的 `clone()` 执行[浅拷贝](#容器的浅拷贝)。

### 容器类型与赋值号

类型标注末尾的 `>` 和赋值号 `=` 之间可以省略空格。`let xs: list<i32>=[];` 与 `let xs: list<i32> = [];` 等价。嵌套类型也遵循这条[解析规则](grammar.md#解析约定)。

```rust
let xs: list<i32>=[];
let grid: list<list<i32>>=[];
let scores: dict<str, list<i32>>={:};
let flags: list<bool>=[3 >= 2];  // 右侧的 >= 是比较运算符，结果为 [true]
```

### 记录与字典

记录和元组都能把不同类型的值组合在一起。元组按位置读取，记录按字段名读取。记录创建后不能增删字段或改写字段值。记录的类型、构造和解构都用一对竖线包裹。

```rust
let id = 1001;
let user: |id: i32, name: str| = |id, name: "Alice"|;
let |id: uid, name| = user;
print("{} {}", uid, name);  // 1001 Alice
// user.id = 2;                // 错误，记录字段不可写

let empty: |:| = |:|;          // 空记录
let |:| = empty;               // 匹配空记录，不引入绑定
```

构造时，`|id|` 是 `|id: id|` 的简写。解构时，`id: uid` 把字段 `id` 绑定为 `uid`，`name` 绑定同名变量。需要忽略字段时写 `name: _`。

连续的 `||` 始终表示逻辑或。若最后一个字段也是记录，在内层结束符之后加上外层的尾随逗号，写成 `|,|`。这个规则同样适用于类型和模式。

```rust
let item: |pos: |x: i32, y: i32|,| = |pos: |x: 3, y: 4|,|;
let |pos: |x, y|,| = item;
let flags = |on_axis: x == 0 || y == 0|;
```

字典的键集合可以在运行时变化，所有键共用一个键类型，所有值共用一个值类型。即使用 `let` 绑定字典，也可以修改其内容。反过来，`var` 允许用同类型的新记录替换整个记录，仍不能改写单个字段。

```rust
let scores: dict<str, i32> = {:};
scores["Alice"] = 10;  // 新增键
scores["Alice"] = 20;  // 更新值
scores.remove("Alice");
```

具名的 `struct` 仍按[结构体与方法](#结构体与方法)的规则允许修改字段。表达式中的 `{:}` 表示空字典，`{}` 表示空块。

### 单元素元组

`(42)` 是分组表达式，值仍为整数 `42`。`(42,)` 是只含一个整数的元组。类型和模式中也要保留这个逗号。

```rust
let t: (i32,) = (42,);
let n = t.0;             // 42
match t {
    (v,) => print("{}", v),
}
```

### 元组位置访问

元组位置从零开始，用点号后的一串十进制数字表示。可以从左到右连续访问嵌套元组，每一步都在编译期检查位置是否有效。

```rust
let t = ((10, 20), (30, 40));
let x = t.0.1;          // 20，等价于 (t.0).1
let y = t.1.0;          // 30
let ratio = 0.1;        // 浮点数
let bounds = (2, 5);
let xs = bounds.0..bounds.1;  // [2, 3, 4]

// let a = t.0x1;       // 不接受十六进制位置
// let b = t.-1;        // 不接受负数位置
// let c = t.0.2;       // 内层元组只有两个元素
```

### 尾随逗号

用逗号分隔的非空列表都可以在最后一项后加一个逗号，包括函数参数和实参、字段、枚举变体、容器类型参数、元组、模式和 `match` 分支。尾随逗号不改变项数。单元素元组和[单字段位置变体](#枚举与模式匹配)的逗号必写。

```rust
let pair: (i32, str,) = (1, "one",);
let names: dict<i32, str,> = {
    1: "one",
    2: "two",
};
match pair {
    (id, name,) => print("{} {}", id, name,),
}
```

### 字符与字符串转义

字符和字符串使用相同的转义规则。反斜杠必须引出合法转义。要写入一个反斜杠，源码中写两个。

| 写法             | 解码结果                           |
| ---------------- | ---------------------------------- |
| `\n`、`\t`、`\r` | 换行、水平制表符、回车             |
| `\0`             | 空字符（U+0000）                   |
| `\\`、`\'`、`\"` | 反斜杠、单引号、双引号             |
| `\u{1F642}`      | 对应的 Unicode 标量值，此处为 `🙂` |

```rust
let path = "C:\\Users\\Tom";       // 实际内容为 C:\Users\Tom
let slash = '\\';                  // 一个反斜杠
let lines = "a\nb";               // 长度为 3
let text = "a\\nb";               // 长度为 4，反斜杠后是字母 n
let smile = '\u{1F642}';          // 与 '🙂' 相同
let quote = "他说：\"你好\"";
```

未知转义 `"\q"`、不完整的 `'\u{}'` 和超出标量值范围的 `"\u{110000}"` 都会在编译期报错。字符串写成 `"\\q"` 时合法，内容是反斜杠和字母 `q`。即使字面量位于不会执行的分支中，编译器也会检查转义。[输出函数的格式检查](#内建函数与方法)在调用执行时进行。

### 数字分隔符

数字字面量中可以用单个 `_` 分隔相邻的两位数字，分组长度不限，数值保持不变。十六进制中的 `A` 到 `F` 和 `a` 到 `f` 也算数字。浮点数的整数部分、小数部分和指数部分各自分组。

```rust
let count = 1_000_000;        // 1000000
let color = 0xFF_AA_00;       // 0xFFAA00
let pi = 3.141_592_653;       // 3.141592653
let scale = 1.2e1_0;          // 1.2e10
let steps = 1_000..1_006:2;   // [1000, 1002, 1004]
```

分隔符不能连续出现，也不能紧挨进制前缀、小数点、指数标记或指数符号。因此 `1__2`、`123_`、`0x_FF`、`1._5` 和 `1e-_2` 都不合法。[元组位置](#元组位置访问)仍只接受连续的十进制数字，例如第十一个元素写作 `t.10`。

### 字面量的上下文类型

编译器在当前表达式内推断类型。声明的类型标注、赋值目标、函数形参和返回类型都可以提供期望类型。它还可以传入块的尾表达式、`if` 和 `match` 的各分支、构造时的字段、容器的键和元素。

```rust
fn consume(xs: list<i32>) {}

fn empty_counts() -> dict<str, i32> {
    return {:};
}

fn main() {
    consume([]);                         // 形参要求 list<i32>
    var xs = [1, 2];
    xs = [];                             // 赋值目标是 list<i32>
    let rows: list<list<i64>> = [[], [1]];
    let counts = empty_counts();
    // let unknown = [];                 // 编译错误，元素类型未知
    // let missing = {:};                // 编译错误，键和值的类型未知
}
```

同一表达式中需要相同类型的位置也能相互约束。例如 `[[], [1]]` 的两个元素都推断为 `list<i32>`。单独写 `let xs = [];` 会在声明处报错，编译器不会从后面的 `xs.push(1);` 反推类型。

整数字面量按上下文选择 `i32`、`u32` 或 `i64`，没有约束时默认 `i32`。浮点字面量为 `f64`。已经确定类型的变量仍须遵守原有类型检查规则。

```rust
let n = 1;                  // i32
let wide: i64 = 1;
let count: u32 = 1;
let next = wide + 1;        // 右侧的 1 按 i64 检查
let ratio = 0.5;            // f64
// let bad: u32 = -1;       // 编译错误，字面量越界
// let mixed: i64 = n;      // 编译错误，需显式写 n as i64
```

### 浅不可变与共享对象

元组、记录和枚举的成员一经构造就不能替换。成员引用的列表、字典和结构体仍可修改。读取或解构成员会保留共享引用，其他持有同一对象的代码也能看到修改。

```rust
enum Packet { Data(list<i32>,) }

fn main() {
    let xs = [1, 2];
    let pair = (xs, 0);
    let r = |items: xs|;
    let p = Packet::Data(xs,);

    pair.0.push(3);              // xs 为 [1, 2, 3]
    r.items[0] = 10;             // xs 为 [10, 2, 3]
    let Packet::Data(items,) = p;
    items.push(4);               // xs 为 [10, 2, 3, 4]
    // r.items = [5];            // 编译错误，不能替换记录字段
}
```

`pair.0`、`r.items`、`items` 和 `xs` 始终指向同一个列表。写入 `r.items[0]` 修改的是列表元素，记录字段仍指向原列表。`Packet` 只有一个变体，因此可以直接用 `let` 解构。多变体枚举可在 `match` 分支中取得同样的共享引用。

上述三种复合值的类型都包含列表，均不满足[字典键](#字典键类型)的递归不可变要求。通过任何引用修改列表或字典时，都要遵守[遍历期间的修改限制](#遍历期间修改容器)。

### 字典键类型

编译器在确定 `dict<K, V>` 的类型时检查键类型 `K`，即使字典为空也要检查。键须递归不可变，值类型 `V` 没有这一限制。

- `i32`、`u32`、`i64`、`f64`、`bool`、`char`、`str` 和 `()` 可以作键。
- 元组的每个元素、记录的每个字段都必须能作键。枚举须检查所有变体的全部字段。
- 列表、字典和结构体可变，不能直接作键，也不能嵌套在键中。用 `let` 绑定不会改变这一点。

例如，坐标可以用元组或记录表示。按[内容比较](#相等比较)查找键时，可以重新构造同一个坐标。

```rust
let grid = {(1, 0): "right"};
let direction = grid[(1, 0)];           // "right"
let cells = {|x: 1, y: 0|: [3, 4]};
let items = cells[|x: 1, y: 0|];        // [3, 4]
```

下面的 `Route` 有一个变体包含列表，因此整个枚举类型都不能作键，即使字典里只用到了 `Home`。

```rust
enum Route {
    Home(),
    Path(list<i32>,),
}
```

```rust
let names = {Route::Home(): "home"};      // 编译错误，Route::Path 含列表
let xs = [1, 2];
let index = {(xs, 3): "entry"};           // 编译错误，元组的首个元素是列表
let empty: dict<|ids: list<i32>|, str> = {:}; // 编译错误，记录的 ids 字段是列表
```

#### 字典键的等价关系

字典使用同一套规则判断两个键是否对应同一条目。插入、更新、查询、删除和比较两个字典时都适用。

键按[内容比较](#相等比较)，其中所有 `f64` 的 NaN 彼此等价，`0.0` 和 `-0.0` 也等价。这条规则递归应用于元组、记录和枚举中的键成员。写入等价键只更新已有条目的值，保留其[插入位置](#字典的插入顺序)。

下面假定参数 `a` 和 `b` 都是 NaN，即使它们的位模式不同，仍能查到同一条目。

```rust
fn compare_keys(a: f64, b: f64) {
    let d = {(a, 0.0): "first"};
    d[(b, -0.0)] = "updated";
    let count = d.len();                 // 1
    let value = d[(a, 0.0)];             // "updated"
    let same = d == {(b, 0.0): "updated"}; // true
    d.remove((b, -0.0));
    let found = d.contains((a, 0.0));    // false
}
```

普通浮点 `==` 遵循 IEEE 754。正负零相等，NaN 与任何值比较都不相等，包括它自身。字典的值也遵循普通比较规则。

```rust
fn compare_nan(n: f64) {
    // 假定 n 是 NaN
    let scalar = n == n;                // false
    let as_key = {n: 1} == {n: 1};      // true
    let as_value = {1: n} == {1: n};    // false
}
```

## 表达式与赋值

乘除和取模优先于加减，比较优先于逻辑运算。`&&` 和 `||` 采用短路求值。按条件选择一个值时使用 [`if` 表达式](#条件表达式)。完整优先级见[表达式文法](grammar.md#表达式)。

```rust
let x = 1 + 2 * 3;                   // 7
let ok = x != 0 && 21 / x == 3;      // x 为 0 时跳过除法

let wide = x as i64;
let i = 3.5 as i32;                  // 截断为 3

var total = 0;
total += 1;
total = total * 2;
```

`as` 允许标量间的显式转换和同类型转换，不能在不同容器类型之间转换。

赋值是语句，目标可以是可重新绑定的名字、可写字段或可写索引。`while`、`loop` 和 `for` 也都是语句。`if` 和 [`match`](#枚举与模式匹配) 可以取值，也可以独立使用。

### 比较运算

`<`、`<=`、`>`、`>=`、`==` 和 `!=` 优先级相同，禁止连续使用。每次比较的两个操作数类型必须一致，结果为 `bool`。检查多个条件时用 `&&` 或 `||` 连接。

```rust
let x = 42;
let inside = 0 <= x && x < 100;  // true
let outside = x < 0 || x >= 100; // false
let same = (x < 100) == inside;  // true，比较两个 bool

// let a = 0 <= x < 100;          // 语法错误，连续比较
// let b = x == 42 == true;       // 语法错误，连续相等比较
// let c = x < 100 == inside;     // 语法错误，混合比较
```

如果中间的值来自函数调用，先用 `let x = get_value();` 保存结果，再写 `0 <= x && x < 100`，这样只调用一次 `get_value()`。

### 赋值目标与求值顺序

调用结果和元组成员都可以继续访问字段或下标。编译器检查最后写入的位置。例如，元组成员不能替换，但它所引用的列表允许写入元素。

```rust
fn first_row(rows: list<list<i32>>) -> list<i32> {
    rows[0]
}

fn main() {
    let rows = [[10, 20]];
    let pair = (rows[0], 0);
    first_row(rows)[0] = 12;
    pair.0[1] += 3;             // rows 现在是 [[12, 23]]
    // pair.0 = [1];            // 编译错误，元组成员不可替换
    // first_row(rows) = [1];   // 编译错误，调用本身不可写
}
```

普通赋值和复合赋值都先求右值，再从左到右求出写入位置。以 `get_list()[next_index()] += delta();` 为例，调用顺序为 `delta()`、`get_list()`、`next_index()`，每个函数只调用一次。随后读取该位置的当前值，加上已保存的增量，成功后写回同一位置。

```rust
fn delta(xs: list<i32>) -> i32 {
    xs[0] = 20;
    2
}

fn main() {
    let xs = [10];
    xs[0] += delta(xs);         // 先执行 delta，再读取 20，最终写入 22
}
```

普通字典赋值可以新增键。复合赋值需要先读取旧值，缺键会触发 `panic`。赋值只作语句，不能连续写成 `a = b = c;`。

### 整数溢出

`i32`、`u32` 和 `i64` 的整数算术结果超出类型范围时触发运行时 `panic`，包括无符号减法下溢、有符号最小值取负和最小值除以 `-1`。复合赋值在运算成功后才写回。字面量本身超出目标类型范围时，编译器直接报错。检查负整数字面量时连同负号一起判断，所以 `-2147483648` 可以表示 `i32` 的最小值。

```rust
let max: i32 = 2147483647;
let min: i32 = -2147483648;
let wide: i64 = 2147483648;       // 合法
// let bad: i32 = 2147483648;     // 编译错误，超出 i32 范围
let overflow = max + 1;           // 执行加法时 panic
```

### 相等比较

`==` 比较两个同类型值的当前内容，`!=` 返回相反的结果。即使两个对象分别创建，内容相同也可以相等。

| 类型                 | 比较规则                                                                      |
| -------------------- | ----------------------------------------------------------------------------- |
| 整数、`bool`、`char` | 按值比较，类型不同须先显式转换                                                |
| `f64`                | 正负零相等，NaN 与任何值都不相等                                              |
| `str`                | 逐个比较 Unicode 标量值，序列须完全一致                                       |
| `()`                 | 两个单元值总是相等                                                            |
| 元组、列表           | 长度相同且各位置的元素分别相等                                                |
| 记录、结构体         | 各同名字段的值分别相等                                                        |
| 枚举                 | 变体标签相同，且该变体的各字段分别相等                                        |
| 字典                 | 按[键的等价关系](#字典键的等价关系)匹配键集合，逐键比较对应的值，忽略插入顺序 |

复合值的成员递归使用同一套比较规则。下面两个列表最初包含内容相同的记录。通过别名替换其中一个列表的元素后，两个列表的比较结果随之改变。

```rust
let a = [|score: 80|, |score: 90|];
let b = [|score: 80|, |score: 90|];
let alias = a;
let before = a == b;             // true
alias[0] = |score: 95|;
let changed = a != b;            // true
let same = a[0] == |score: 95|;  // true
```

字典按键查找对应的值进行比较。[插入顺序](#字典的插入顺序)仍决定遍历顺序，所以两个相等的字典调用 `keys()` 后可能得到不同的列表。

```rust
let a = {"x": 1, "y": 2};
let b = {"y": 2, "x": 1};
let equal = a == b;                    // true
let same_order = a.keys() == b.keys(); // false，["x", "y"] 和 ["y", "x"] 顺序不同
let swapped = a == {"x": 2, "y": 1};   // false，两个键对应的值都变了
let missing = a == {"x": 1, "z": 2};   // false，键集合不同
```

#### 循环引用与共享

含循环引用的值按递归展开后的内容比较。只要沿对应字段或元素能观察到的内容都相等，环的长度和对象的共享方式就不影响结果。

下图用箭头表示节点的 `next` 字段，括号内是 `value` 字段。相同的字母表示同一个节点。

```text
a(1) → a
b(1) → c(1) → b
d(1) → e(2) → d
```

- `a == b` 为 `true`。从两边沿着 `next` 读取到的值都是 `1, 1, 1, …`。
- `a == d` 为 `false`。即使先比较 `next`，再次遇到 `(a, d)` 时也只跳过这条分支，仍要比较 `a.value` 和 `e.value`，它们分别是 `1` 和 `2`。

同样，两个位置共享一个子列表，或分别指向两个内容相等的子列表，都能得到相等的结果。

```rust
let x = [1];
let shared = [x, x];
let separate = [[1], [1]];
let before = shared == separate; // true
x[0] = 2;
let after = shared == separate;  // false，shared 的两个子列表现在都是 [2]
```

### 块表达式

普通代码块可以用在需要表达式的位置。块内的语句按顺序执行。正常执行到块末尾时，最后一个没有分号的表达式称为**尾表达式**，它的值和类型就是整个块的值和类型。没有尾表达式时，块的值为 `()`。

```rust
let n = {
    let x = 2;
    x + 1
};                      // n 是 i32，值为 3
let u = { n + 1; };     // 内层分号丢弃了计算结果，u 为 ()
let v = {};             // 空块的值也是 ()
```

右花括号外的分号结束变量声明。块内声明的 `x` 只在块内可见。[函数体](#函数)也遵循相同的块取值规则。

### 条件表达式

`if` 后可以接任意多个 `elif` 分支，最后可以接一个 `else` 分支。各条件必须为 `bool`，按书写顺序依次检查。遇到第一个为真的条件后，执行对应的块并跳过其余条件和分支。所有条件都为假时执行 `else` 块。所有正常结束的分支必须给出相同类型的值。

```rust
let max = if a > b { a } else { b };
let sign = if x > 0 {
    1
} elif x < 0 {
    -1
} else {
    0
};
```

省略 `else` 等价于写了 `else {}`，因此整个表达式的类型为 `()`。独立使用的 `if` 可以省略末尾分号。

```rust
if x > 0 { print("positive"); }
// let n = if x > 0 { 1 };  // 错误：真分支为 i32，隐含的假分支为 ()
```

通过 `return`、`break` 或 `continue` 提前离开的路径不参与结果类型检查。下例中只有 `x` 非零时才会给 `q` 赋初值。

```rust
fn quotient(x: i32) -> i32 {
    let q = if x == 0 { return 0; } else { 12 / x };
    return q;
}
```

## 函数

普通参数需要类型标注。标量按值复制，容器传递共享引用。省略返回类型表示返回 `()`。

函数正常执行到末尾时，返回函数体的值。末尾可以直接写一个表达式，也可以显式写 `return 表达式;`。`return` 会立即退出整个函数。

```rust
fn add(a: i32, b: i32) -> i32 {
    a + b
}

fn divide(a: i32, b: i32) -> i32 {
    if b == 0 { return 0; }
    a / b
}

fn greet(name: str) {
    print("hello, {}", name);
}
```

`add` 中的 `a + b` 与 `return a + b;` 等价。若写成 `a + b;`，分号会丢弃结果，函数体的值变为 `()`，与声明的 `i32` 不符。若所有分支都已显式返回，函数末尾无需再写表达式。

### 参数绑定

函数和方法的普通参数默认与 `let` 绑定一样，不能重新赋值。需要重新绑定的参数在名字前写 `var`，每个参数单独声明。调用处照常传入表达式，调用者的变量无需声明为 `var`。

```rust
fn pow(base: i32, var exp: i32) -> i32 {
    var result = 1;
    while exp > 0 {
        result *= base;
        exp -= 1;
    }
    // base = 2;  // 编译错误，base 未声明为 var
    result
}

fn main() {
    let n = 3;
    let value = pow(2, n);  // 8，n 仍为 3
}
```

重新绑定只改变本次调用中的参数。通过参数修改共享列表时，其他引用也能看到修改。下面的 `push` 修改传入的列表，随后的赋值让局部名字 `xs` 指向新列表。

```rust
fn replace(var xs: list<i32>) -> list<i32> {
    xs.push(2);
    xs = [3];
    xs
}

fn main() {
    let original = [1];
    let result = replace(original);
    // original 为 [1, 2]，result 为 [3]
}
```

若将 `replace` 的参数改成 `xs: list<i32>`，`xs.push(2)` 仍然合法，`xs = [3]` 会在编译期报错。

## 控制流

循环有三种形式。使用 `while` 检查条件，使用 `loop` 重复执行直到主动退出，使用 `for-in` 遍历区间或容器。`break` 退出当前循环，`continue` 跳过本轮剩余语句。在 `for-in` 中，`continue` 会继续取下一个元素。

```rust
var n = 3;
if n > 0 {
    print("positive");
} elif n == 0 {
    print("zero");
} else {
    print("negative");
}

// while
while n > 0 {
    n = n - 1;
}

// loop（无限循环）
loop {
    if n == 0 { break; }
    n -= 1;
}

// for-in：迭代循环
for x in [1, 2, 3] {
    print("{}", x);
}
```

### 迭代源与解构

`for 模式 in 表达式` 中，`in` 右侧的表达式决定每轮取得什么类型的元素，左侧的模式决定如何[绑定或解构](#解构绑定)这个元素。

| 迭代源                                       | 每轮的元素类型 |
| -------------------------------------------- | -------------- |
| `list<T>`，包括[区间生成的列表](#区间与步长) | `T`            |
| [字符串](#遍历字符串) `str`                  | `char`         |
| [字典](#遍历字典) `dict<K, V>`               | `(K, V)`       |

元组和记录不能直接遍历，即使成员类型相同。把它们放进列表后，每轮可以取出一个完整的元组或记录，再用模式拆开。

```rust
let pair = (1, 2);
let point = |x: 3, y: 4|;
// for n in pair {}              // 错误，迭代源是元组
// for n in point {}             // 错误，迭代源是记录

let pairs = [pair, (5, 6)];
for (x, y) in pairs {
    print("{} {}", x, y);
}

let users = [|id: 1, name: "Alice"|, |id: 2, name: "Bob"|];
for |id, name| in users {
    print("{} {}", id, name);
}
```

### 遍历字符串

`char` 表示一个 Unicode 标量值，`str` 是不可变的标量值序列。字符串长度、下标和遍历都以标量值为单位，底层编码不影响结果。下标从零开始，越界会触发运行时 `panic`。

```rust
let s = "A你🙂";
let n = s.len();        // 3
let first = s[0];       // 'A'
let second = s[1];      // '你'
let last = s[2];        // '🙂'
// let bad = s[3];      // 越界，触发 panic
for c in s {
    print("{}", c);  // 依次输出 A、你、🙂
}
```

看起来像一个字符的文本可能由多个标量值组成。例如 `"é".len()` 为 `1`，而 `"e\u{301}".len()` 为 `2`。后者包含字母 `e` 和一个组合重音符，遍历时会分别读到 `'e'` 和 `'\u{301}'`。

`for c in s` 每轮得到一个 `char`。字符串字面量、变量和返回 `str` 的函数调用都可以直接用作迭代源。迭代源只求值一次，空字符串的循环体执行零次。

```rust
var count = 0;
for c in "hello world" {
    if c == 'o' { count += 1; }
}
print("{}", count);  // 2
```

### 遍历字典

遍历 `dict<K, V>` 时，每轮得到一个 `(K, V)` 元组，键在前，值在后。可以直接解构，也可以用一个名字接收整个键值对。空字典的循环体执行零次。

```rust
let scores: dict<str, i32> = {"Alice": 95, "Bob": 87};
for (name, score) in scores {
    print("{} {}", name, score);
}
for entry in scores {             // entry 的类型为 (str, i32)
    print("{} {}", entry.0, entry.1);
}

var total = 0;
for (_, score) in scores {
    total += score;
}
print("{}", total);            // 182
```

只需要键时写 `for (name, _) in scores`。即使写成 `for name in scores`，`name` 也会绑定整个元组。循环体内应遵守[遍历期间修改容器](#遍历期间修改容器)的规则。

### 字典的插入顺序

字典按键的插入顺序遍历。字面量按源码书写顺序插入，新键追加到末尾。更新已有键的值会保留原位置，删除后重新插入则排到末尾。`clone()` 保留复制时的顺序。

```rust
let d = {"banana": 2, "apple": 1, "orange": 3};
d["apple"] = 10;              // apple 仍排在第二位
let saved = d.clone();
d.remove("banana");
d["banana"] = 20;             // banana 现在排在末尾

let before = saved.keys();    // ["banana", "apple", "orange"]
let keys = d.keys();          // ["apple", "orange", "banana"]
let values = d.values();      // [10, 3, 20]
for (k, v) in d {
    print("{} {}", k, v);  // 依次输出 apple 10、orange 3、banana 20
}
```

在字典未被修改的情况下，`keys()` 和 `values()` 返回的两个列表中，同一下标的键和值对应 `for-in` 遍历到的同一个键值对。

### 获取键列表和值列表

对 `dict<K, V>` 调用 `keys()` 得到 `list<K>`，调用 `values()` 得到 `list<V>`。每次调用都创建一个新列表，每个键值对贡献一个元素，相同的值会重复出现。空字典返回对应类型的空列表。

```rust
let d = {"a": 1};
let keys = d.keys();       // ["a"]
let values = d.values();   // [1]

d["a"] = 2;
d["b"] = 2;
print("{}", keys.len());   // 1
print("{}", values[0]);    // 1

keys.push("c");
values[0] = 99;
print("{}", d.contains("c"));  // false
print("{}", d["a"]);           // 2
let current = d.values();         // [2, 2]
```

### 容器的浅拷贝

列表和字典的 `clone()`、字典的 `keys()` 和 `values()` 每次都创建独立的外层容器。外层的增删和替换只影响当前容器。若元素引用可变对象，副本仍指向同一个对象，通过任一引用修改其内容，其他引用也能看到。

```rust
let a = [[1, 2], [3, 4]];
let b = a.clone();
b[0].push(5);   // a[0] 和 b[0] 都是 [1, 2, 5]
b[0] = [9];     // a[0] 仍为 [1, 2, 5]，b[0] 变为 [9]
```

字典副本和 `values()` 返回的列表都保留复制时的值。多个键指向同一对象时，复制后仍然共享该对象。

```rust
let scores = [90, 85];
let d = {"Alice": scores, "Bob": scores};
let copy = d.clone();
let values = d.values();

values[0].push(100);       // 两个字典的两个键和 values[1] 都指向 [90, 85, 100]
copy.remove("Alice");      // d 仍有两个键
values[0] = [60];          // d["Alice"] 仍为 [90, 85, 100]
d["Bob"] = [70];           // copy["Bob"] 和 values[1] 仍指向原列表
```

`keys()` 返回的列表也可以独立修改。由于[字典键](#字典键类型)必须递归不可变，键内部不会包含可变对象。

[遍历限制](#遍历期间修改容器)作用于正在遍历的具体对象。遍历外层副本时可以增删未被遍历的原容器中的元素。若正在遍历共享的内层列表，通过副本对它调用 `push` 仍会触发 `panic`。

### 遍历期间修改容器

`for-in` 直接遍历列表或字典时，禁止增删该列表的元素或该字典的键。运行时会在修改发生前触发 `panic`。检查针对容器对象，通过别名或函数参数访问同一对象时也生效。

```rust
let xs = [1, 2, 3];
let alias = xs;
for x in xs {
    alias.push(x);           // 首轮触发 panic，xs 仍为 [1, 2, 3]
}
```

需要增删原容器中的元素时，可以显式遍历另一个列表。

```rust
let xs = [1, 2, 3];
for x in xs.clone() {
    xs.push(x);              // 最终为 [1, 2, 3, 1, 2, 3]
}

let d = {"a": 1, "b": 2};
for k in d.keys() {
    d.remove(k);             // 遍历独立的键列表，最终 d 为空
}
```

循环正常结束、`break` 或 `return` 都会结束相应的遍历。`continue` 只跳过本轮剩余语句。同一容器有多层遍历时，最后一层退出后才能增删。

**遍历期间可以替换已有元素。** 每轮开始时，循环读取当前位置的最新值并完成绑定。此后替换该位置的值，本轮的绑定仍然保留原值。修改尚未访问的位置，后续迭代会读到新值。

```rust
let xs = [1, 2, 3];
let alias = xs;
for x in xs {
    if x == 1 {
        xs[0] = 10;          // 本轮的 x 仍为 1
        alias[1] = 20;       // 下一轮会读到 20
    }
    print("{}", x);       // 依次输出 1、20、3
}

let scores = {"Alice": 90, "Bob": 80};
for (name, score) in scores {
    if name == "Alice" {
        scores["Bob"] = 85;
    }
    scores[name] = score + 5;
}
// 最终为 {"Alice": 95, "Bob": 90}
```

上例中的 `scores[name]` 总是更新已有键。如果改为给新键 `scores["Carol"]` 赋值，就会在插入前触发 `panic`。

### 区间与步长

区间表达式生成一个新的可变列表 `list<T>`。可以把结果保存在变量中，作为函数参数或返回值，也可以直接遍历。Gibberish 没有独立的 `range` 类型。

```rust
fn evens(n: i32) -> list<i32> {
    0..n:2
}

let xs = evens(6);          // [0, 2, 4]
let alias = xs;
alias.push(6);              // xs 和 alias 共享 [0, 2, 4, 6]
let last = xs[3];           // 6
let total = sum_list(1..=3); // 调用开头的求和函数，得到 6
let count = (0..10:2).len(); // 5
```

区间写作 `起点..终点:步长` 或 `起点..=终点:步长`。省略冒号和步长时，步长固定为 `1`。若要倒序遍历，显式写负步长。方向与端点不符时得到空列表。`..` 排除终点，`..=` 只在步进恰好到达终点时包含终点。

| 区间                      | 依次取得的值        |
| ------------------------- | ------------------- |
| `10..=0:-2`               | `10, 8, 6, 4, 2, 0` |
| `10..0:-2`                | `10, 8, 6, 4, 2`    |
| `0..=10:3`                | `0, 3, 6, 9`        |
| `5..0`、`0..5:-1`、`5..5` | 空                  |
| `5..=5`、`5..=5:-1`       | `5`                 |

```rust
for i in 0..10 {
    if i == 5 { continue; }       // 跳过 5，下一轮 i 为 6
    print("{}", i);
}

var end = 10;
var stride = 2;
for i in 0..end:stride {
    end = 100;
    stride = 5;
    print("{}", i);            // 仍然输出 0, 2, 4, 6, 8
}
```

求值区间表达式时，依次求出起点、终点和步长，各求值一次。循环体内修改 `end` 或 `stride` 不会改变本次遍历。保存一个含有 `n` 个元素的列表需要 O(n) 空间。直接用 `for-in` 遍历区间时，编译器可以在保持行为一致的前提下[省去中间列表](lowering.md#区间生成列表)。

步长不能为零。编译器能确定步长为零时直接报错，例如 `0..10:0`。动态步长为零时在首次判断区间是否为空之前触发 `panic`。

整数区间只在下一项仍落在区间内时才执行步进加法。闭区间取到终点后立即结束。即使下一步会越过整数类型的边界，也不会为一个无需生成的值触发溢出。这条规则同样适用于直接遍历区间的 `for-in`。

```rust
let hi: i32 = 2147483647;
let lo: i32 = -2147483648;
let last = (hi - 1)..=hi;       // [2147483646, 2147483647]
let skip = (hi - 1)..=hi:2;     // [2147483646]
let down = (lo + 1)..=lo:-1;    // [-2147483647, -2147483648]
```

## 结构体与方法

`impl` 中没有接收者的关联函数通过 `::` 调用。方法的第一个参数写作 `self` 或 `var self`，调用 `p.norm()` 时会自动把 `p` 作为首参传入，等价于 `Point::norm(p)`。方法通过共享引用读写结构体字段。

```rust
struct Point { x: f64, y: f64 }

impl Point {
    // 关联函数（无 self，类似静态方法）
    fn new(x: f64, y: f64) -> Point {
        return Point { x, y };      // 字段简写
    }
    // 方法（第一个参数是 self）
    fn norm(self) -> f64 {
        return (self.x * self.x + self.y * self.y).sqrt();
    }
    fn shift(self, dx: f64, dy: f64) {
        self.x += dx;               // 可修改字段（struct 是可变对象）
        self.y += dy;
    }
}

fn main() {
    let p = Point::new(3.0, 4.0);
    let len = p.norm();             // 5.0
    p.shift(1.0, 1.0);
    print("{}", p.x);            // 4.0
}
```

### 接收者绑定

接收者只能是 `impl` 内方法的第一个参数，类型由 `impl` 指定。与[普通参数](#参数绑定)一样，`self` 默认不可重新绑定，写成 `var self` 后可以在方法内改为指向同类型的另一个对象。两种写法都允许修改当前对象的可写字段。

```rust
struct Counter { value: i32 }

impl Counter {
    fn increment(self) {
        self.value += 1;
    }

    fn restart(var self, start: i32) -> Counter {
        self = Counter { value: start };
        self.increment();
        self
    }
}

fn main() {
    let original = Counter { value: 5 };
    original.increment();              // original.value 变为 6
    let next = original.restart(10);    // next.value 为 11
    // original.value 仍为 6
}
```

`restart` 中的赋值只改变本次调用的局部绑定。随后的 `self.increment()` 操作新对象，调用者通过返回值取得它。若把签名改为 `fn restart(self, start: i32) -> Counter`，给 `self` 赋值会在编译期报错。

## 枚举与模式匹配

枚举值由变体标签和该变体携带的数据组成。位置变体按元组的位置和类型检查字段，具名变体按[记录](#记录与字典)的字段名和类型检查字段。[读取枚举字段](#读取枚举字段)时必须解构变体。

```rust
enum Shape {
    Circle(f64,),                   // 单字段位置变体
    Rect |w: f64, h: f64|,          // 记录变体
    Empty(),                        // 零参数元组变体
}
```

构造和匹配变体时都必须写出完整限定名 `枚举名::变体名`。位置变体沿用元组的逗号规则。只有一个字段时，声明、构造和匹配都必须保留末尾的逗号。函数和方法调用仍可省略尾随逗号。

| 字段       | 声明                | 构造               | 模式               |
| ---------- | ------------------- | ------------------ | ------------------ |
| 零个       | `Empty()`           | `E::Empty()`       | `E::Empty()`       |
| 一个单元值 | `Unit((),)`         | `E::Unit((),)`     | `E::Unit(_,)`      |
| 一个整数   | `Int(i32,)`         | `E::Int(42,)`      | `E::Int(n,)`       |
| 一个元组   | `Pair((i32, i32),)` | `E::Pair((1, 2),)` | `E::Pair((x, y),)` |
| 两个整数   | `Move(i32, i32)`    | `E::Move(1, 2)`    | `E::Move(x, y)`    |

```rust
let s: Shape = Shape::Empty();
// let s: Shape = Shape::Empty;  // 错误，缺少圆括号
// let s: Shape = Empty();       // 不能省略枚举名
// let s: Shape = .Empty();      // 不支持点号简写
```

具名变体的声明、构造和匹配都沿用记录的竖线写法。空记录变体也要保留 `|:|`。下面两个变体都没有字段，匹配时通过变体标签区分。

```rust
enum Message { Quit(), Reset |:| }

let msg = Message::Reset |:|;
match msg {
    Message::Quit() => print("quit"),
    Message::Reset |:| => print("reset"),
}
```

`match` 对被匹配的表达式只求值一次，按源码顺序尝试各分支，执行首个模式匹配且守卫成立的分支。选中分支的值就是整个 `match` 的值。

`=>` 右侧写一个表达式。需要多条语句时可以用[块表达式](#块表达式)。相邻分支之间用逗号分隔，即使前一个分支以 `}` 结束也要写逗号。最后一个分支的逗号可省略。

```rust
let s = Shape::Circle(2.0,);
let area = match s {
    Shape::Circle(r,) => {
        let pi: f64 = 3.14159;
        let r2 = r * r;
        pi * r2
    },
    Shape::Rect |w, h| => w * h,
    Shape::Empty() => 0.0,
};
```

圆形分支中，分号结束 `r2` 的声明，尾表达式 `pi * r2` 给出面积。若在尾表达式后加分号，该分支的值就会变成 `()`，与其他分支的 `f64` 类型不一致。

与 [`if` 表达式](#条件表达式)一样，所有正常结束的分支结果类型必须一致。通过 `return`、`break` 或 `continue` 提前离开的路径不参与类型统一。

编译器不检查 `match` 是否覆盖所有输入。运行时，守卫为假就继续尝试下一分支。**没有分支命中时一律触发 `panic`**，即使分支返回 `()` 或结果被丢弃。独立使用的 `match` 可以省略末尾分号，分号不改变未命中时的行为。

```rust
let n = 42;
match n {
    0 => print("zero"),
    _ => {},  // 明确忽略其他值。删掉这个分支后，n 为 42 时会 panic
};
```

用 `match` 取值时，兜底分支也要符合结果类型。例如 `match n { 0 => "zero", _ => "other" }` 返回字符串。

```rust
let s = Shape::Circle(2.0,);
let e = Shape::Rect |w: 3.0, h: 4.0|;
let empty = Shape::Empty();

match s {
    Shape::Circle(r,) => print("circle radius {}", r),
    Shape::Rect |w, h| => print("rect {}x{}", w, h),
    Shape::Empty() => print("empty"),
}

// 字面量与变量绑定
let n = 2;
match n {
    0 => print("zero"),
    1 => print("one"),
    x => print("other: {}", x),   // 变量绑定
}

// 带守卫
match n {
    x if x < 0 => print("negative"),
    x if x == 0 => print("zero"),
    _ => print("positive"),
}

// 元组解构
let a = 1;
let b = 2;
match (a, b) {
    (0, 0) => print("origin"),
    (x, 0) => print("on x-axis at {}", x),
    (0, y) => print("on y-axis at {}", y),
    (x, y) => print("({}, {})", x, y),
}
```

每个分支只写一个模式。首版不支持 `1 | 2 => ...` 这样的或模式。多个变体可以分开写分支，多个布尔条件可以在守卫中用 `||` 连接。守卫可能为假，下面用 `_` 覆盖其余输入。

```rust
let small = match n {
    x if x == 1 || x == 2 => true,
    _ => false,
};
```

当前版本没有内建的 `Option<T>` 和 `Result<T, E>`。需要让调用者处理失败时，可以为具体类型定义枚举，再用 `match` 显式处理。

```rust
enum Lookup {
    Found(i32,),
    Missing(),
}

fn lookup(scores: dict<str, i32>, name: str) -> Lookup {
    if scores.contains(name) {
        return Lookup::Found(scores[name],);
    }
    Lookup::Missing()
}
```

### 负数字面量模式

模式中可以在整数或浮点字面量前写一个负号，例如 `-1`、`-0xFF`、`-3.14`、`-1.5e3`。解构元组和枚举时也可以这样匹配字段。

```rust
let direction = match (-1, 0) {
    (-1, 0) => "left",
    (0, -1) => "down",
    _ => "other",
};
```

数值必须符合被匹配位置的类型，例如 `u32` 不能匹配 `-1`。模式不接受 `+1`、`--1`、`-x` 或 `-(1 + 2)`。需要计算后再比较时，可以写守卫，如 `v if v == -x`。

### 读取枚举字段

即使已知当前变体，或所有变体都有同名同类型的字段，也不能直接用点号读取枚举字段。`let Shape::Circle(r,) = s;` 会被拒绝，因为 `Shape` 还有另外两个变体。用 `match` 解构后，守卫和分支体可以直接使用绑定的名字。

```rust
let s = Shape::Rect |w: 3.0, h: 4.0|;
// let width = s.w;  // 错误，不能直接读取变体字段
let width = match s {
    Shape::Rect |w, h: _| => w,
    _ => 0.0,
};
```

如果枚举只有一个变体，且字段模式也一定能匹配，就可以按[解构绑定](#解构绑定)的规则在 `let`、`var` 或 `for-in` 中取出字段。元组变体仍属于枚举，不能像普通元组一样按位置访问。

```rust
enum UserId { Id(i32,) }

fn number(id: UserId) -> i32 {
    // id.0              // 错误，id 的类型是 UserId
    let UserId::Id(n,) = id;
    n
}
```

### 模式绑定与通配符

模式中的裸名字总会创建新绑定，大小写不影响含义。例如 `Empty` 会绑定整个值，只有 `Shape::Empty()` 才匹配指定变体。新名字在当前分支的守卫和分支体中可见，可以遮蔽外层同名变量。

```rust
let expected = 10;
let n = 42;
let result = match n {
    x if x == expected => 0,  // 守卫读取外层的 expected
    expected => expected,     // 新绑定的 expected 为 42
};
print("{} {}", result, expected);  // 42 10
```

单独的 `_` 匹配任意值，不创建变量，不能在表达式中读取。`_x` 和 `_temp` 仍是可以读取的普通名字。同一模式可以多次使用 `_`，但不能重复绑定同一个名字。要判断两个位置的值是否相等，可以在守卫中比较。

```rust
let same = match (3, 5) {
    // (x, x) => true,     // 错误，重复绑定 x
    (x, y) if x == y => true,
    (_, _) => false,
};
```

## 内建函数与方法

`input()` 或 `input(prompt: str)` 从标准输入读取一行，返回 `(bool, str)`。读到一行时返回 `(true, 内容)`，包括内容为空的空行；正常输入结束返回 `(false, "")`。末尾没有换行的最后一行仍返回成功。行结束符 LF、CRLF、CR 被去掉，其他空白和内嵌 NUL 保留。

可选提示文字原样输出，不添加换行，不解释 `{}`，并在等待输入前刷新标准输出。输入为 Unicode 文本：Windows 控制台使用宽字符接口，管道和重定向输入按 UTF-8 解码。非法编码和读取失败触发 `panic`。Windows 控制台可用 Ctrl+Z 再回车结束输入；文件或管道关闭时也会正常结束。

```rust
fn main() {
    loop {
        let (has_line, line) = input("> ");
        if !has_line || line == "quit" { break; }
        print("收到：{}", line);
    }
}
```

`input` 与 `print`、`error` 使用普通调用语法，不能定义同名顶层函数。交互式笔记本见 [M8.1](../examples/m8.1.gib)，原 [M6.1](../examples/m6.1.gib) 保留预置命令以便独立演示。

`print()` 写入标准输出，`error()` 写入标准错误。两者使用普通函数调用语法，输出后换行，正常返回 `()`。调用 `error()` 本身不会终止程序。

格式串可以是字符串字面量或运行时得到的字符串。每个 `{}` 按顺序对应一个后续实参。执行调用时检查格式，格式非法或占位符数量与实参数量不符会触发运行时 `panic`。即使格式串是字面量，也只在执行到该调用时检查。

```rust
let fmt = "value {}";
print(fmt, 5);                // 标准输出 value 5
error("missing {}", "id");    // 标准错误 missing id，随后继续执行
print("done");

if false {
    print("{} {}", 1);        // 没有执行，不触发 panic
}
error("{} {}", 1);            // 执行到这里才因少一个实参触发 panic
```

| 接收者       | 方法                                                                                        |
| ------------ | ------------------------------------------------------------------------------------------- |
| `str`        | `len()`、`contains(sub)`、`split(sep)`                                                      |
| `list<T>`    | `len()`、`push(x)`、`pop()`、`insert(i, x)`、`remove(i)`、`contains(x)`、`clone()`          |
| `dict<K, V>` | `len()`、`contains(k)`、`remove(k)`、[`keys()`、`values()`](#获取键列表和值列表)、`clone()` |
| 标量等       | `to_str()`                                                                                  |
| `f64`        | `sqrt()`、`abs()`、`floor()`、`ceil()`、`pow(e: f64)`                                       |

## 不支持的特性

| 特性                               | 取舍                                                                          |
| ---------------------------------- | ----------------------------------------------------------------------------- |
| `const` 声明                       | 当前版本保留该关键字，顶层和函数内均不支持该声明。局部绑定使用 `let` 或 `var` |
| 指针 `*const` / `*mut`、裸地址     | 采用共享引用语义                                                              |
| `&` / `&mut` / `*`（解引用）       | `*` 仅作乘法                                                                  |
| 借用检查、生命周期 `'a`            | 语义简化                                                                      |
| `mut` 关键字                       | 由 `var` / `let` 替代                                                         |
| 泛型函数 `fn f<T>(...)`            | 类型系统简化                                                                  |
| trait、`dyn` 分发                  | 不支持                                                                        |
| 定长数组 `[T; N]`                  | 由 `list<T>` 替代                                                             |
| `union`                            | 用 `enum` 替代                                                                |
| `Result` 传播后缀 `?`              | 用 `match` 显式处理                                                           |
| `macro_rules!`、`#[...]`           | [内建输出函数](#内建函数与方法)使用普通调用语法                               |
| `unsafe`、`extern "C"`             | 不支持                                                                        |
| `mod` / `use` / `pub`              | 单文件、全公开                                                                |
| 并发（thread / async / await）     | 不支持                                                                        |
| 运算符重载                         | 不支持                                                                        |
| 内建 `Option<T>` 和 `Result<T, E>` | 引入泛型后再讨论。当前可为具体类型自行定义枚举                                |
| 块注释、`#define`、`#include`      | 仅支持行注释，不引入预处理器                                                  |
