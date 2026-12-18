"""验收 M6 编译链及复杂语义，只断言程序状态和退出码。"""

import argparse
import os
from pathlib import Path
import re
import subprocess


ROOT = Path(__file__).resolve().parents[1]
VERIFY = "fn verify(ok: bool) { if !ok { match 0 {} } }\n"

MILESTONES = {
    "m1.1": "verify(x == 14 && y == 24);",
    "m1.2": "verify(result == 16 && x == 10);",
    "m2.1": "verify(result == 1);",
    "m2.2": "verify(total == 30 && i == 11);",
    "m3.1": "verify(result == 10);",
    "m3.2": "verify(values == [2, 5, 6] && total == 13);",
    "m3.3": 'verify(preview(body, 6) == "学习 Gib…"); verify(body.len() == 21);',
    "m3.4": 'verify(search(notes, "Gibberish") == [1, 3]); verify(search(notes, "") == [1, 2, 3]);',
    "m4.1": 'verify(draft.title == "学习计划" && draft.body == "阅读语法\\n编写示例" && draft.tag == "学习");',
    "m4.2": 'verify(notes.keys() == [1, 3] && next_id == 4); verify(notes[1] == "本周学习计划");',
    "m4.3": 'verify(index["学习"] == [1, 2]); verify(index["编程"] == [1]);',
    "m4.4": "verify(ids == [1, 2, 3, 4, 5]);",
    "m5.1": 'verify(note.title == "本周计划" && note.archived && note.tags == ["学习"]);',
    "m5.2": "verify(cursor == 4);",
    "m5.3": 'verify(original.title == "计划" && original.tags == ["学习"]); verify(revision.title == "修订计划" && revision.tags == ["学习", "待办"]);',
    "m5.4": "verify(active == 2 && archived == 1 && characters == 9 && average == 3.0);",
    "m6.1": '''
        verify(book.notes.keys() == [1, 2] && book.next_id == 4);
        let final_stats = book.summary();
        verify(final_stats.active == 2 && final_stats.archived == 0 && final_stats.characters == 20);
        verify(book.select("", "学习", false) == [1, 2]);
        verify(!book.notes[1].archived && !book.notes[2].archived);
    ''',
}

VALID = {
    "expression_returns": '''
        struct S { a: i32, b: i32 }
        fn identity(x: i32) -> i32 { x }
        fn binary_return() -> i32 { let x = 1 + { return 7; }; }
        fn call_return() -> i32 { let x = identity({ return 8; }); }
        fn list_return() -> i32 { let xs: list<i32> = [1, { return 9; }]; }
        fn tuple_return() -> i32 { let t: (i32, i32) = (1, { return 10; }); }
        fn record_return() -> i32 { let r = |a: 1, b: { return 11; }|; }
        fn struct_return() -> i32 { let s = S { a: 1, b: { return 12; } }; }
        fn assign_return() -> i32 { var x = 0; x = { return 13; }; }
        fn short_return() -> i32 { let x = false || { return 14; }; 0 }
        fn main() {
            verify(binary_return() == 7 && call_return() == 8 && list_return() == 9);
            verify(tuple_return() == 10 && record_return() == 11 && struct_return() == 12);
            verify(assign_return() == 13 && short_return() == 14);
        }
    ''',
    "recursion": "fn fact(n: i32) -> i32 { if n == 0 { 1 } else { n * fact(n - 1) } } fn main() { verify(fact(6) == 720); }",
    "forward_call": "fn main() { verify(later() == 7); } fn later() -> i32 { 7 }",
    "short_circuit": "fn main() { verify(!(false && 1 / 0 == 0)); verify(true || 2147483647 + 1 == 0); if false { print(\"{} {}\", 1); } }",
    "integer_limits": "fn main() { let a = -2147483648; let b: i64 = -9223372036854775808; let c: u32 = 4294967295; verify(a % -1 == 0); verify(b % -1 == 0); verify(c / 3 == 1431655765); }",
    "numeric_context": "fn main() { let wide: i64 = 2147483648; verify(1 + wide == 2147483649); let xs: list<list<i64>> = [[], [2147483648]]; verify(xs[1][0] == wide); let inferred = [[], [1]]; verify(inferred[1] == [1]); }",
    "assignment_order": "fn delta(xs: list<i32>) -> i32 { xs[0] = 20; 2 } fn receiver(xs: list<i32>, calls: list<i32>) -> list<i32> { calls[0] += 1; xs } fn index(calls: list<i32>) -> i32 { calls[0] += 10; 0 } fn main() { let xs = [10]; let calls = [0]; receiver(xs, calls)[index(calls)] += delta(xs); verify(xs[0] == 22 && calls[0] == 11); }",
    "return_cleanup": "fn leave(xs: list<i32>) -> i32 { for x in xs { for y in xs { if y == x { return y; } } } 0 } fn main() { let xs = [1,2]; verify(leave(xs) == 1); xs.push(3); for x in xs { if x == 1 { continue; } break; } xs.push(4); verify(xs == [1,2,3,4]); }",
    "nested_loop_cleanup": "fn main() { let xs = [1,2]; let ys = [3,4]; for x in xs { for y in ys { break; } ys.push(x); } xs.push(5); verify(ys == [3,4,1,2]); }",
    "live_iteration": "fn main() { let xs = [1,2]; var sum = 0; for x in xs { if x == 1 { xs[1] = 9; } sum += x; } verify(sum == 10); let d = {1:2, 3:4}; for (k,v) in d { d[k] = v + 1; } verify(d.values() == [3,5]); }",
    "dictionary_order": "fn main() { let d = {1:10, 2:20}; d[1] = 11; verify(d.keys() == [1,2]); d.remove(1); d[1] = 12; verify(d.keys() == [2,1]); verify(d == {1:12,2:20}); let keys = d.keys(); for k in keys { d.remove(k); } verify(d.len() == 0); }",
    "unicode_and_nul": r'''fn main() { let s = "A你🙂\0e\u{301}"; verify(s.len() == 6); verify(s[2] == '🙂' && s[3] == '\0'); verify(s[2].to_str() == "🙂"); var n = 0; for c in s { n += 1; } verify(n == 6); verify("a,,".split(",") == ["a", "", ""]); }''',
    "ranges": "fn main() { verify((5..=0:-2) == [5,3,1]); let empty: list<i32> = []; verify((1..1) == empty); verify((2147483646..=2147483647) == [2147483646,2147483647]); let a: i64 = 9223372036854775806; let b: i64 = 9223372036854775807; let xs = a..=b; verify(xs.len() == 2 && xs[1] == b); }",
    "tuple_record_unit": "fn unit(x: ()) -> () { x } fn pair(x: (i32, str)) -> (i32, str) { x } fn main() { let t = pair((3,\"a\")); verify(t.0 == 3 && t.1 == \"a\"); let a = |z:2,a:1|; let b = |a:1,z:2|; verify(a == b); let xs = [unit(())]; verify(xs[0] == ()); }",
    "enum_patterns": "enum E { A((i32,str),), B |x: i32| } fn main() { let e = E::A((3,\"s\"),); let n = match e { E::B |x| => x, E::A((n, \"s\"),) if n > 0 => n, _ => 0 }; verify(n == 3); let sign = match (-1, 0) { (-1, x) => x + 7, _ => 0 }; verify(sign == 7); }",
    "single_variant": "enum E { Item(list<i32>,) } fn main() { let xs = [1]; let E::Item(items,) = E::Item(xs,); items.push(2); verify(xs == [1,2]); }",
    "cycles": "struct Node { value: i32, children: list<Node> } fn main() { let a = Node { value:1, children:[] }; a.children.push(a); let b = Node { value:1, children:[] }; let c = Node { value:1, children:[] }; b.children.push(c); c.children.push(b); verify(a == b); c.value = 2; verify(a != b); }",
    "nan_keys": "fn main() { let n = 0.0 / 0.0; verify(n != n); let d = {(n, 0.0): 1}; d[(n, -0.0)] = 2; verify(d.len() == 1 && d[(n, 0.0)] == 2); verify(d == {(n, -0.0): 2}); verify({1:n} != {1:n}); }",
    "shallow_clone": "fn main() { let xs = [[1]]; let ys = xs.clone(); ys.push([2]); ys[0].push(3); verify(xs.len() == 1 && xs[0] == [1,3]); let d = {1:xs}; let e = d.clone(); e.remove(1); verify(d.contains(1)); }",
    "mutable_parameters": "fn replace(var xs: list<i32>) -> list<i32> { xs.push(2); xs = [3]; xs } fn main() { let xs = [1]; let ys = replace(xs); verify(xs == [1,2] && ys == [3]); }",
    "casts_math": "fn main() { let a: i64 = 42; verify(a as f64 == 42.0); verify(3.9 as i32 == 3); verify(65 as char == 'A'); verify(9.0.sqrt() == 3.0); verify(2.0.pow(3.0) == 8.0); }",
}

PANICS = {
    "add_overflow": "let x = 2147483647 + 1;",
    "sub_overflow": "let x = -2147483648 - 1;",
    "mul_overflow": "let x = 2147483647 * 2;",
    "unsigned_underflow": "let zero: u32 = 0; let x = zero - 1;",
    "wide_overflow": "let max: i64 = 9223372036854775807; let x = max + 1;",
    "neg_overflow": "let min = -2147483648; let x = -min;",
    "division_zero": "let x = 1 / 0;",
    "division_overflow": "let x = -2147483648 / -1;",
    "negative_index": "let xs = [1]; let x = xs[-1];",
    "upper_index": "let xs = [1]; let x = xs[1];",
    "unicode_index": 'let x = "🙂"[1];',
    "missing_key": "let d = {1:2}; let x = d[2];",
    "empty_pop": "let xs: list<i32> = []; xs.pop();",
    "active_alias": "let xs = [1]; let alias = xs; for x in xs { alias.push(x); }",
    "active_dictionary": "let d = {1:2}; for (k,v) in d { d[3] = v; }",
    "active_nested": "let xs = [1]; for x in xs { for y in xs { break; } xs.push(2); }",
    "format_missing": 'print("{} {}", 1);',
    "format_extra": 'print("done", 1);',
    "format_invalid": 'print("{x}", 1);',
    "match_miss": "let n = match 1 { 2 => 3 };",
    "zero_step": "let step = 0; let xs = 0..0:step;",
    "cast_range": "let x = 2147483648.0 as i32;",
    "cast_unicode": "let x = 55296 as char;",
}

INVALID = {
    "immutable": "fn main() { let x = 1; x = 2; }",
    "self_reference": "fn main() { let x = x; }",
    "scope": "fn main() { { let x = 1; } let y = x; }",
    "mixed_type": "fn main() { let a = 1; let b: i64 = a; }",
    "literal_range": "fn main() { let x = 2147483648; }",
    "empty_inference": "fn main() { let xs = []; }",
    "mutable_key": "fn main() { let d: dict<list<i32>,str> = {:}; }",
    "enum_key": "enum E { A(), B(list<i32>,) } fn main() { let d = {E::A():1}; }",
    "record_write": "fn main() { let r = |x:1|; r.x = 2; }",
    "tuple_write": "fn main() { let t = (1,2); t.0 = 3; }",
    "string_write": 'fn main() { let s = "a"; s[0] = \'b\'; }',
    "parameter_write": "fn f(x:i32) { x = 2; } fn main() {}",
    "argument_count": "fn f(x:i32) {} fn main() { f(); }",
    "argument_type": "fn f(x:i32) {} fn main() { f(true); }",
    "missing_return": "fn f(x:bool) -> i32 { if x { return 1; } } fn main() {}",
    "break_outside": "fn main() { break; }",
    "duplicate_pattern": "fn main() { let (x,x) = (1,2); }",
    "refutable_binding": "fn main() { let (1,x) = (1,2); }",
    "multi_variant_binding": "enum E { A(), B() } fn main() { let E::A() = E::A(); }",
    "variant_field": "enum E { A |x:i32| } fn main() { let e = E::A |x:1|; let x = e.x; }",
    "variant_arity": "enum E { A(i32,) } fn main() { let e = E::A(1); }",
    "static_zero_step": "fn main() { let xs = 1..4:0; }",
}


def command(args):
    result = subprocess.run([str(arg) for arg in args], cwd=ROOT, capture_output=True, timeout=45)
    if result.returncode:
        raise RuntimeError(f"命令失败：{args}\n{result.stderr.decode('utf-8', errors='replace')}")
    return result


def execute(name, source, compiler, runtime, work, expected=0, *, environment=None, heap_limit=None, stdin_data=b""):
    path = work / f"{name}.gib"
    path.write_text(source, encoding="utf-8")
    ir = command([compiler, "--ir", path])
    ll = path.with_suffix(".ll")
    module = ir.stdout.decode("utf-8")
    if heap_limit is not None:
        module, points = re.subn(
            r"(\bcall\s+void\s+@gib_rt_collect\s*\(\s*\))",
            r"\1\n  call void @gib.test.heap()", module)
        if not points:
            raise RuntimeError(f"{name} 缺少可插入堆验收的回收安全点")
        if "declare void @gib_panic(" not in module:
            module += "\ndeclare void @gib_panic(i32)\n"
        module += f'''
declare i64 @gib_rt_live_objects()
define internal void @gib.test.heap() {{
entry:
  %count = call i64 @gib_rt_live_objects()
  %excess = icmp ugt i64 %count, {heap_limit}
  br i1 %excess, label %fail, label %ok
fail:
  call void @gib_panic(i32 8)
  unreachable
ok:
  ret void
}}
'''
    ll.write_text(module, encoding="utf-8")
    bc = path.with_suffix(".bc")
    optimized = work / f"{name}.opt.ll"
    command(["llvm-as", ll, "-o", bc])
    command(["opt", "-passes=verify", "-disable-output", bc])
    command(["opt", "-S", "-passes=mem2reg,verify", bc, "-o", optimized])
    for level, module in (("O0", ll), ("O2", optimized)):
        executable = work / f"{name}.{level}.exe"
        command(["clang++", "--target=x86_64-w64-windows-gnu", f"-{level}", module, runtime, "-o", executable])
        result = subprocess.run([str(executable)], input=stdin_data, capture_output=True, timeout=10, env=environment)
        (work / f"{name}.{level}.stdout").write_bytes(result.stdout)
        (work / f"{name}.{level}.stderr").write_bytes(result.stderr)
        if result.returncode != expected:
            raise RuntimeError(f"{name}/{level}：预期退出 {expected}，实际 {result.returncode}，详见 {work}")


def verify(compiler, runtime, work, *, environment=None):
    work.mkdir(parents=True, exist_ok=True)
    for name, checks in MILESTONES.items():
        source = (ROOT / "examples" / f"{name}.gib").read_text(encoding="utf-8")
        command([compiler, "--tokens", ROOT / "examples" / f"{name}.gib"])
        command([compiler, "--ast", ROOT / "examples" / f"{name}.gib"])
        original, _ = source.rsplit("}", 1)
        execute(name, VERIFY + original + checks + "\n}", compiler, runtime, work, environment=environment)
        print(f"通过里程碑 {name}", flush=True)
    for name, source in VALID.items():
        execute(name, VERIFY + source, compiler, runtime, work, environment=environment)
    for name, body in PANICS.items():
        execute(name, "fn main() { " + body + " }", compiler, runtime, work, expected=1, environment=environment)
    for name, source in INVALID.items():
        path = work / f"invalid_{name}.gib"
        path.write_text(source, encoding="utf-8")
        for mode in ("--check", "--ir"):
            result = subprocess.run([str(compiler), mode, str(path)], capture_output=True, timeout=10)
            if result.returncode == 0 or result.stdout:
                raise RuntimeError(f"非法程序 {name}/{mode} 未被拒绝或发布了输出")
    print(f"通过：{len(MILESTONES)} 个里程碑、{len(VALID)} 个语义场景、{len(PANICS)} 个运行时错误、{len(INVALID)} 个静态错误。")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=ROOT / "build/gibc.exe")
    parser.add_argument("--runtime", type=Path, default=ROOT / "build/libgib_runtime.a")
    parser.add_argument("--work", type=Path, default=ROOT / ".cache/m6-acceptance")
    parser.add_argument("--gc-stress", action="store_true", help="在每个回收安全点强制回收")
    args = parser.parse_args()
    environment = {**os.environ, "GIB_GC_STRESS": "1"} if args.gc_stress else None
    verify(args.compiler.resolve(), args.runtime.resolve(), args.work.resolve(), environment=environment)


if __name__ == "__main__":
    main()
