# Gibberish 文法参考

[首页](../README.md) · [语言指南](language.md) · [待定设计](development.md#待定设计)

本文用 EBNF 描述 Gibberish 的文法，起始符号为 `Program`。解析成功时须消费完整个 Token 序列。引号包围终结符，`(...)` 分组，`|` 表示选择，`?`、`*`、`+` 分别表示可选、零次或多次、一次或多次。`(* ... *)` 是文法注释。

## 词法

扫描时跳过空白和 `//` 行注释。关键字、布尔字面量和内建类型名不能作普通标识符。`CharContent` 表示除单引号和反斜杠之外的一个 Unicode 标量值，`StringContent` 表示除双引号和反斜杠之外的一个 Unicode 标量值。`AnyCharExceptNewline` 指换行符之外的字符。

```ebnf
(* 标识符与通配符，按最长匹配扫描 *)
Ident       ::= Letter (Letter | Digit | "_")*
              | "_" (Letter | Digit | "_")+
Wildcard    ::= "_"
Letter      ::= "a".."z" | "A".."Z"
Digit       ::= "0".."9"

(* 数字段与整数字面量 *)
DecDigits   ::= Digit ("_"? Digit)*
HexDigits   ::= HexDigit ("_"? HexDigit)*
IntLit      ::= DecInt | HexInt
DecInt      ::= DecDigits
HexInt      ::= "0x" HexDigits
HexDigit    ::= "0".."9" | "a".."f" | "A".."F"

(* 成员访问点号后的元组位置 *)
TupleIndex  ::= Digit+

(* 浮点字面量 *)
FloatLit    ::= DecDigits "." DecDigits ExpPart?
              | DecDigits ExpPart
ExpPart     ::= ("e" | "E") ("+" | "-")? DecDigits

(* 字符与字符串 *)
CharLit     ::= "'" (Escape | CharContent) "'"
StringLit   ::= '"' (Escape | StringContent)* '"'
Escape      ::= "\\" ( "n" | "t" | "r" | "0" | "\\" | "'" | '"' | "u" "{" HexDigit+ "}" )

(* 布尔 *)
BoolLit     ::= "true" | "false"

(* 关键字（保留字，不能作 Ident） *)
Kw          ::= "let" | "var" | "const" | "fn" | "struct" | "enum" | "impl"
              | "if" | "elif" | "else" | "while" | "loop" | "for" | "in"
              | "match" | "return" | "break" | "continue"
              | "self" | "as"

(* 预声明类型名（保留字，不能作 Ident） *)
BuiltinType ::= SimpleType | "list" | "dict"
SimpleType  ::= "i32" | "u32" | "i64" | "f64" | "bool" | "char"
              | "str"

(* 运算符 *)
Op          ::= "+" | "-" | "*" | "/" | "%"
              | "==" | "!=" | "<" | "<=" | ">" | ">="
              | "&&" | "||" | "!"
              | "=" | "+=" | "-=" | "*=" | "/=" | "%="
              | ":"
              | "->" | "=>"
              | ".." | "..="                        (* 区间 *)

(* 分隔符 *)
Punct       ::= "(" | ")" | "[" | "]" | "{" | "}"
              | "," | ";" | "." | "::" | "|"

(* 空白与注释 *)
Whitespace  ::= (" " | "\t" | "\r" | "\n")+
LineComment ::= "//" AnyCharExceptNewline*
```

[数字分隔符](language.md#数字分隔符)只能出现在同一段内两位有效数字之间。先验证分隔符的位置，再忽略它计算数值。`123_`、`1__2`、`0x_FF`、`1_.5`、`1._5`、`1e_10` 和 `1e+_2` 均为词法错误。扫描十进制整数后紧接的 `._` 和数字时，按小数部分的非法分隔符报错，避免把 `1._5` 拆成成员访问。以 `_` 开头的 `_5` 仍按标识符规则扫描。`TupleIndex` 和 Unicode 转义中的十六进制数字均不接受分隔符。

扫描[字符或字符串字面量](language.md#字符与字符串转义)时，每个未被转义的反斜杠都必须开始一个完整的 `Escape`。未知或不完整的转义在编译期报错，不能回退为普通字符。字符字面量解码后必须恰好包含一个 Unicode 标量值。Unicode 转义 `\u{...}` 中的十六进制数必须落在 `U+0000` 至 `U+D7FF` 或 `U+E000` 至 `U+10FFFF`。字符和字符串字面量中的 `\u{D800}`、`\u{110000}` 等非法标量值均为编译错误。

## 程序结构

`const` 沿用词法中的保留字规则。当前版本不接受顶层或局部 `const` 声明。

```ebnf
Program     ::= Item*
Item        ::= StructItem
              | EnumItem
              | ImplItem
              | FnItem

StructItem  ::= "struct" Ident "{" FieldList? "}"
FieldList   ::= Field ("," Field)* ","?
Field       ::= Ident ":" Type

EnumItem    ::= "enum" Ident "{" VariantList? "}"
VariantList ::= Variant ("," Variant)* ","?
Variant     ::= Ident "(" ")"                       (* 零字段位置变体 *)
              | Ident TupleType                      (* 非空位置变体 *)
              | Ident RecordType                     (* 记录变体，允许空记录 *)
TypeList    ::= Type ("," Type)* ","?

ImplItem    ::= "impl" Ident "{" (FnItem | MethodItem)* "}"

FnItem      ::= "fn" Ident "(" ParamList? ")" ("->" Type)? Block
MethodItem  ::= "fn" Ident "(" Receiver ("," ParamList?)? ")" ("->" Type)? Block
Receiver    ::= "var"? "self"
ParamList   ::= Param ("," Param)* ","?
Param       ::= "var"? Ident ":" Type
```

## 类型

```ebnf
Type        ::= SimpleType
              | "list" "<" Type ","? ">"
              | "dict" "<" Type "," Type ","? ">"
              | "(" ")"                             (* 单元类型 *)
              | TupleType
              | RecordType
              | Ident                                (* struct 或 enum 类型名 *)
TupleType   ::= "(" Type "," TypeList? ")"
RecordType  ::= "|" (":" | FieldList) "|"
```

`list` 和 `dict` 是保留的容器名，使用时要写完整的类型参数。`()` 表示单元类型。单元素元组的类型、值和模式都必须写出元素后的逗号，例如 `(i32,)`、`(42,)` 和 `(v,)`。

`|id: i32, name: str|` 表示记录类型，`|:|` 表示空记录类型。`record` 是文档中的类型类别名，不占用关键字。

## 语句

```ebnf
Block       ::= "{" Stmt* Expr? "}"                 (* 可选的尾表达式 *)

Stmt        ::= BindingStmt
              | SimpleStmt
              | IfExpr                              (* 独立使用时可省略分号 *)
              | WhileStmt
              | LoopStmt
              | ForInStmt
              | MatchExpr                           (* 独立使用时可省略分号 *)
              | ReturnStmt
              | BreakStmt
              | ContinueStmt
              | Block

BindingStmt ::= Binding ";"
Binding     ::= ("let" | "var") Pattern (":" Type)? "=" Expr

SimpleStmt  ::= Expr (AssignOp Expr)? ";"
AssignOp    ::= "=" | "+=" | "-=" | "*=" | "/=" | "%="

WhileStmt   ::= "while" Expr Block
LoopStmt    ::= "loop" Block

(* 迭代循环 *)
ForInStmt   ::= "for" Pattern "in" Expr Block

ReturnStmt  ::= "return" Expr? ";"
BreakStmt   ::= "break" ";"
ContinueStmt::= "continue" ";"
```

## 表达式

运算符按优先级从低到高排列。区间运算符和比较运算符各自不可结合，其余二元运算符同级从左向右结合。后缀操作可以串联。`Path` 可以表示变量、变体、类型或关联函数，具体含义由名称解析确定。

```ebnf
(* 优先级从低到高 *)
Expr        ::= RangeExpr
RangeExpr   ::= OrExpr ((".." | "..=") OrExpr (":" OrExpr)?)?

OrExpr      ::= AndExpr ("||" AndExpr)*
AndExpr     ::= CmpExpr ("&&" CmpExpr)*
CmpExpr     ::= AddExpr (CmpOp AddExpr)?
CmpOp       ::= "<" | "<=" | ">" | ">=" | "==" | "!="
AddExpr     ::= MulExpr (("+" | "-") MulExpr)*
MulExpr     ::= UnaryExpr (("*" | "/" | "%") UnaryExpr)*

UnaryExpr   ::= ("-" | "!") UnaryExpr
              | CastExpr
CastExpr    ::= PostfixExpr ("as" Type)*

PostfixExpr ::= PrimaryExpr PostfixOp*
PostfixOp   ::= "(" ArgList? ")"        (* 函数/方法调用 *)
              | "." Ident               (* 字段访问或方法名 *)
              | "." TupleIndex          (* 元组位置访问 *)
              | "[" Expr "]"            (* 索引访问 *)

ArgList     ::= Expr ("," Expr)* ","?

PrimaryExpr ::= Literal
              | Block
              | IfExpr
              | MatchExpr
              | "self"
              | "(" Expr ")"             (* 分组 *)
              | "(" ")"                  (* 单元字面量 *)
              | "(" Expr "," ExprList? ")"    (* 元组字面量 *)
              | "[" ExprList? "]"        (* 列表字面量 *)
              | DictLit
              | RecordLit
              | QualifiedPath RecordLit     (* 记录变体构造 *)
              | Ident "{" FieldInitList? "}"  (* 普通结构体构造 *)
              | Path                     (* 后接实参时由 PostfixOp 处理 *)

IfExpr      ::= "if" Expr Block ("elif" Expr Block)* ("else" Block)?
MatchExpr   ::= "match" Expr "{" MatchArmList? "}"
MatchArmList ::= MatchArm ("," MatchArm)* ","?
MatchArm    ::= Pattern ("if" Expr)? "=>" Expr

ExprList    ::= Expr ("," Expr)* ","?

DictLit     ::= "{" (":" | DictEntryList) "}"
DictEntryList ::= DictEntry ("," DictEntry)* ","?
DictEntry   ::= OrExpr ":" Expr         (* 键类型由语义检查限制 *)

RecordLit   ::= "|" (":" | FieldInitList) "|"

FieldInitList ::= FieldInit ("," FieldInit)* ","?
FieldInit   ::= Ident ":" Expr
              | Ident                    (* 简写：x 等价于 x: x *)

Path        ::= Ident | QualifiedPath
QualifiedPath ::= Ident "::" Ident

Literal     ::= IntLit | FloatLit | StringLit | CharLit | BoolLit
```

内建函数 [`input`、`print` 和 `error`](language.md#内建函数与方法) 的名字按 `Ident` 扫描，调用复用 `Path` 和 `PostfixOp`。`input` 接受零个参数或一个 `str` 提示参数，返回 `(bool, str)`。输出格式串与实参是否匹配由运行时检查，格式错误在执行该调用时触发 `panic`；输入提示不解释格式占位符。

## 模式

```ebnf
Pattern     ::= Wildcard                              (* 通配 *)
              | Ident                                 (* 变量绑定 *)
              | Literal                               (* 字面量 *)
              | "-" (IntLit | FloatLit)               (* 负数字面量 *)
              | QualifiedPath "(" ")"                 (* 零字段位置变体 *)
              | QualifiedPath TuplePat                (* 非空位置变体 *)
              | QualifiedPath RecordPat               (* 记录变体 *)
              | Ident "{" FieldPatList? "}"           (* 普通结构体 *)
              | RecordPat                             (* 记录模式 *)
              | TuplePat
TuplePat    ::= "(" Pattern "," PatternList? ")"
RecordPat   ::= "|" (":" | FieldPatList) "|"
PatternList ::= Pattern ("," Pattern)* ","?
FieldPatList::= FieldPat ("," FieldPat)* ","?
FieldPat    ::= Ident ":" Pattern
              | Ident                                 (* 简写，变量绑定同名 *)
```

## 解析约定

- **比较运算**　每个 `CmpExpr` 最多包含一个 `CmpOp`。在同一比较中遇到第二个比较运算符时报语法错误，包括 `a < b == c` 这类混合写法。逻辑运算符两侧可以分别比较，括号内可以独立比较，结果仍须通过[类型检查](language.md#比较运算)。
- **类型结束符与赋值号**　词法器按最长匹配将 `>=` 扫描为一个 Token。仅当解析器在 `list` 或 `dict` 类型参数末尾期待 `>` 时，才将当前的 `>=` 拆开，消费 `>` 并留下 `=` 供后续解析。两个符号各自保留对应字符的源码位置。嵌套类型末尾的 `>>=` 先扫描为 `>` 和 `>=`，内层消费第一个 `>`，外层再拆分 `>=`。表达式中的比较运算符保持完整，详见[示例](language.md#容器类型与赋值号)。
- **尾随逗号**　非空的逗号分隔列表都允许在最后一项后写一个逗号，包括容器类型参数。尾随逗号不增加元素或参数。单元素元组和单字段位置变体必须写一个逗号，不能再追加一个。
- **记录与逻辑或**　按最长匹配扫描竖线。`||` 始终是逻辑或，不能拆成两个记录分隔符。记录类型、字面量和模式都可用外层列表的尾随逗号隔开相邻的结束符，例如 `|pos: |x: i32|,|`。空记录写作 `|:|`，不接受 `||` 或 `| |`。
- **块表达式**　块末尾的 `Expr ";"` 是表达式语句，末尾不带分号的 `Expr` 是尾表达式。此规则也适用于嵌套块、`if` 和 `match`，例如 `{ { 1 } }` 的值为 `1`，`{ if c { 1 } else { 2 } }` 的值为 `1` 或 `2`。空块 `{}` 的值为 `()`。
- **字典与块**　`{:}` 表示空字典。`{ key }` 是块，`{ key: 1 }` 是字典。区间终点后的冒号优先引出步长，因此 `{ 0..10:2 }` 是以区间为尾表达式的块，`{"even": 0..10:2}` 是字典。`{ (0..10): 2 }` 能解析为字典，但区间产生的列表不能作键，类型检查时报错。
- **结构体字面量**　在 `if`、`elif`、`while`、`for-in` 和 `match` 的头部，紧跟表达式的 `{` 开始语句块或分支列表。需要构造结构体时加括号，例如 `if (Point { x: 1.0, y: 2.0 }.norm() > 0.0) { ... }`。
- **迭代循环**　`for` 后直接解析模式，再读取 `in` 和迭代源。例如 `for (x, y) in pairs` 中的括号属于元组模式。
- **赋值目标**　`SimpleStmt` 先解析完整表达式。遇到 `AssignOp` 时再解析右侧表达式，由类型检查器验证左侧的最终位置。`(x, y) = pair;` 可以解析，但元组表达式不可写，类型检查时报错。解构声明仍写作 `let (x, y) = pair;`。赋值不能出现在表达式中，`a = b = c;` 和 `if x = 1 {}` 均不合法。
- **调用与构造**　`f(x)`、`Point::norm(p)` 和 `Shape::Circle(x,)` 均可按路径和调用后缀解析。解析器需保留实参列表是否有尾随逗号，等名称解析确认是单字段位置变体后检查逗号。普通函数、关联函数和方法调用不要求尾随逗号。
- **具名字段**　普通结构体使用 `Point { x, y }`。记录变体在构造和匹配时用完整限定名加记录，如 `Shape::Rect |w, h|`。限定名后的单个 `|` 开始记录，`||` 仍为逻辑或。
- **元组位置与浮点数**　遇到点号先按最长匹配识别 `..=`、`..` 或单独的 `.`。在成员访问的单点号之后，若下一项以数字开头，只读取连续的十进制数字作为 `TupleIndex`，遇到下一个点就停止。`t.0.1` 切为 `t`、`.`、`0`、`.`、`1`，`t.0..1` 切为 `t`、`.`、`0`、`..`、`1`。普通数字仍按字面量规则扫描，`0.1` 是一个 `FloatLit`。
- **区间与步长**　`..` 排除终点，`..=` 允许取到终点。`start..end:k + 1` 的步长是 `k + 1`。同一层只能写一个区间运算符，`a..b..c` 和 `0..10:` 均不合法。对区间结果应用后缀操作时加括号，例如 `(0..10:2).len()`。

## 语义约束

- `if` 和 `elif` 的条件必须为 `bool`，按源码顺序求值，首个为真的条件决定执行哪个分支。正常到达分支汇合点的路径必须给出相同类型的值，作为 `if` 的结果。省略 `else` 等价于 `else {}`。提前执行 `return`、`break` 或 `continue` 离开的路径不参与类型统一。若所有路径都提前离开，整个 `if` 也不会正常结束。
- 块正常结束时，类型和值取自尾表达式，缺省为 `()`。块用作独立语句时丢弃结果。
- 函数正常执行到末尾时返回函数体的值。该值和每个显式 `return` 的返回值都必须符合函数声明的返回类型。省略返回类型或使用裸 `return;` 均表示返回 `()`。若控制流无法到达函数末尾，则不要求尾表达式。
- 程序入口 `main` 无参数，返回 `()`。只有 `impl` 内的 `MethodItem` 能声明[接收者](language.md#接收者绑定)，类型由 `impl` 的目标类型确定。只有声明了接收者的方法体才能使用 `self`。`self = other;` 要求声明为 `var self` 且右侧类型与接收者一致。两种接收者都允许写入可写字段。
- `char` 表示一个 Unicode 标量值，`str` 是不可变的标量值序列。`s.len()` 返回标量值个数，`s[i]` 按从零开始的标量值下标返回 `char`，下标越界触发运行时 `panic`。[`for c in s`](language.md#遍历字符串) 按下标递增顺序逐个绑定这些标量值。
- 内建类型名不能用作结构体或枚举名。容器元素类型、字段类型与函数签名在类型检查阶段验证。
- [元组位置访问](language.md#元组位置访问)逐层检查接收者类型和位置。对长度为 `n` 的元组，位置 `i` 必须满足 `0 <= i < n`。接收者不是元组或位置越界时编译报错。
- [字面量的上下文类型](language.md#字面量的上下文类型)来自显式标注、赋值目标、形参、返回类型及所在表达式中的同类型约束。期望类型可传给块尾、分支、构造字段和容器元素。无法唯一确定 `[]` 的元素类型或 `{:}` 的键值类型时编译报错，不从后续语句反推。
- 整数字面量优先采用上下文要求的整数类型，否则默认 `i32`。浮点字面量为 `f64`。紧邻整数字面量的一元负号与其一起检查取值范围。超出类型范围的字面量是编译错误，[整数算术溢出](language.md#整数溢出)在执行该运算时触发 `panic`。
- [记录](language.md#记录与字典)的字段集合及各字段的类型静态确定。`r.f` 只读，即使 `r` 由 `var` 声明也不能写入字段。字典按键类型和值类型检查索引和写入，允许增删键、替换值。枚举的位置字段按元组规则检查，具名字段按记录规则检查，解构时仍需匹配变体标签。
- 元组、记录和枚举的[浅不可变](language.md#浅不可变与共享对象)只限制替换成员。成员的读取和解构保留原类型及共享引用。对 `r.items[0] = v;` 检查列表元素的可写性，对 `r.items = xs;` 检查记录字段的可写性。前者可写入类型匹配的值，后者为编译错误。
- 对显式标注或推断出的 `dict<K, V>`，编译期按[字典键类型](language.md#字典键类型)规则递归检查 `K`。元组、记录和枚举的任意变体中只要有成员直接或间接包含列表、字典或结构体，就拒绝该键类型。
- 字典字面量按源码顺序插入键值对。新键追加到末尾，已有键更新值时位置不变，删除后再插入视为新键。`for-in`、`keys()` 和 `values()` 都遵循[字典的插入顺序](language.md#字典的插入顺序)，`clone()` 保留复制时的顺序。
- 列表和字典的 `clone()`、字典的 `keys()` 和 `values()` 均执行[浅拷贝](language.md#容器的浅拷贝)。每次调用创建独立的外层容器，复制各位置的值并保留其中的共享引用。替换外层元素不改变其他容器中已经保存的引用。
- 位置变体的声明、构造和模式都必须保留圆括号，构造实参和子模式的数量必须与字段数一致。零字段写作 `E::B()`。只有一个字段时，即使字段本身是元组或单元类型，外层逗号也必须保留，例如 `E::Pair((x, y),)`、`E::Unit((),)`。
- 记录变体的构造和模式必须与声明的记录类型匹配。声明为 `Reset |:|` 的变体构造和匹配都写作 `Message::Reset |:|`，不可省略空记录或改用 `()`。
- `Binding` 的类型标注作用于整个模式。初始值只求值一次，再按模式绑定各部分。`for-in` 每轮用当前元素执行一次绑定。
- `for-in` 对 `in` 后的表达式只求值一次。类型检查器先检查[迭代源](language.md#迭代源与解构)，再按元素类型检查循环模式。允许的迭代源为 `list<T>`、`str` 和 `dict<K, V>`，元素类型依次为 `T`、`char` 和 `(K, V)`。
- 直接遍历元组或记录是编译错误，即使成员类型全部相同。元素本身是元组或记录时，可以整体绑定或解构。循环模式不改变元素类型，例如 `for entry in d` 中的 `entry` 绑定整个键值对。
- 只要列表或字典对象仍有活跃的 `for-in` 遍历，任何会改变列表长度或字典键集合的操作都必须在写入前触发运行时 `panic`。检查适用于指向该对象的所有引用。遍历 `xs.clone()` 或 `d.keys()` 时，限制作用于实际遍历的副本或键列表。
- [遍历期间](language.md#遍历期间修改容器)可以替换列表有效下标处的元素或更新字典已有键的值。每轮绑定前读取当前位置的最新值。通过原名、别名或函数参数替换容器中的值，都不会改变已经建立的循环绑定。
- [区间表达式](language.md#区间与步长)每次求值生成一个新的 `list<T>`，其中 `T` 为生成的元素类型。结果遵循普通列表的可变性和共享引用规则。
- 求值区间时，从左到右对起点、终点和步长各求值一次，省略步长时取 `1`。编译期能确定步长为零时报错，否则运行时若步长为零则触发 `panic`，即使区间本应为空。
- 从起点开始，正步长在当前值小于终点时继续，负步长在当前值大于终点时继续。`..=` 还允许当前值等于终点。首次判断失败时得到空列表。整数区间到达闭区间终点后立即结束，只有下一项仍满足边界条件时才执行加法。跨过终点时不补入终点。
- `Binding` 和 `ForInStmt` 的模式必须能匹配初始值类型或元素类型的所有可能值。类型检查时递归检查子模式，任何可能失败的解构都报编译错误，即使初始值恰好匹配。`match` 的单个分支允许匹配失败。
- `var` 引入的所有名字均可重新绑定。`let`、`for-in` 和 `match` 引入的名字均不可重新绑定。写字段或索引还需验证对应对象允许修改，详见[变量与绑定](language.md#变量与绑定)。
- [赋值目标](language.md#赋值目标与求值顺序)可为可重新绑定的名字、可写结构体字段、列表或字典索引。调用和元组位置可以出现在访问链中间。调用本身、元组位置、记录字段、字符串下标和算术结果均不可直接赋值。复合赋值还要求运算合法且结果可写回。
- 先求右值，再从左到右求目标的接收者和下标，各求值一次。普通赋值直接写入，复合赋值从定位到的位置读一次旧值，运算成功后向同一位置写一次。求值或运算失败时不执行后续步骤。
- [普通参数](language.md#参数绑定)逐个声明。`x: T` 禁止对名字 `x` 赋值或复合赋值，`var x: T` 允许在本次调用中将 `x` 重新绑定到同类型的值。调用处无需 `var`，实参可以是任意类型匹配的表达式。两种参数都允许写入可变对象的可写字段或索引。
- `as` 允许标量之间的转换和同类型转换，不允许不同容器类型之间的转换。
- [相等比较](language.md#相等比较)要求两侧类型一致，结果为 `bool`。`==` 按当前内容递归比较，`!=` 对同一次比较的结果取反。共享引用不改变比较规则。支持相等比较的类型未必支持排序或用作字典键。
- 普通 `f64` 相等比较遵循 IEEE 754，NaN 与自身也不相等。[字典键的等价关系](language.md#字典键的等价关系)将所有 NaN 视为等价，正负零也等价。键中嵌套的浮点成员递归使用此规则。
- 同类型字典相等当且仅当按键的等价关系匹配后键集合相同，且每个键在两边对应的值按普通 `==` 递归相等。插入顺序不参与比较。比较时发现一方缺键，`==` 返回 `false`，不会触发缺键 `panic`。
- [循环引用](language.md#循环引用与共享)按递归展开后的内容比较。一次比较中再次遇到同一对对象时跳过当前分支，其余成员仍须检查。一个对象可以与另一侧的多个对象分别比较。
- 模式中的裸 `Ident` 总是引入新绑定，大小写不影响这一规则。`match` 分支的绑定在该分支的守卫和分支体内可见，可遮蔽外层同名绑定。与外层值比较时，另取绑定名并在守卫中比较。
- 同一模式不得重复绑定同一个名字，检查时要计入嵌套模式和字段简写。`_` 可重复匹配任意值，不引入绑定，也不能用作普通标识符。`_x` 等普通名字仍受重复绑定检查。
- [负数字面量模式](language.md#负数字面量模式)中的 `-` 是独立的运算符。类型检查时将负号和数值作为整体，检查其是否符合该位置的类型。例如，`-1` 不能匹配 `u32`，`(-1, x)` 中的 `-1` 按元组首元素的类型检查。
- `match` 只对被匹配的表达式求值一次。选中分支的结果取自 `=>` 右侧的表达式。所有正常结束的分支必须给出相同类型的值。提前退出的路径与 `if` 一样处理。
- `match` 不做穷尽性检查，无论是否取值、是否匹配枚举，都不要求覆盖所有输入。守卫的类型必须为 `bool`，运行时为假则继续尝试下一分支。若所有分支都未命中，一律触发运行时 `panic`，即使结果为 `()` 或被丢弃。空分支列表也遵循此规则，被匹配的表达式求值完成后立即触发 `panic`。
- [枚举字段](language.md#读取枚举字段)只能通过模式解构读取。若接收者为枚举，类型检查器拒绝直接字段访问 `e.name` 和位置访问 `e.0`，即使所有变体都有该字段。方法调用 `e.method()` 仍按方法解析。
