"""验收运行期回收、类型约束与提前退出组合。"""

import argparse
import os
from pathlib import Path
import subprocess

import verify_m6 as base


VALID = {
    "match_empty": 'fn main(){let xs=match 0 {0=>[], _=>[1]}; verify(xs.len()==0);}',
    "if_record": 'fn main(){let r=if true {|xs:[], n:1|} else {|n:2,xs:[3]|}; verify(r.xs.len()==0 && r.n==1);}',
    "dict_context": 'fn main(){let d={1:[],2:[3]}; verify(d[1].len()==0 && d[2][0]==3);}',
    "tuple_context": 'fn main(){let w:i64=2147483648; let xs=[(1,[]),(w,[2])]; verify(xs[0].0==1 && xs[1].0==w && xs[0].1.len()==0);}',
    "record_context": 'fn main(){let w:i64=2147483648; let xs=[|a:[],n:1|,|n:w,a:[2]|]; verify(xs[0].a.len()==0 && xs[1].n==w);}',
    "block_context": 'fn main(){let xs=if true {[]} else {let ys=[1]; ys}; verify(xs.len()==0);}',
    "method_context": 'struct S{x:list<i32>} impl S{fn make()->S{S{x:[]}}} fn main(){let xs=if true {[]} else {S::make().x}; verify(xs.len()==0);}',
    "pattern_context": 'fn main(){let xs=match ([1],) {(ys,) if false=>ys, _=>[]}; verify(xs.len()==0);}',
    "wide_branches": 'fn main(){let w:i64=2147483648; let a=match 0 {0=>1,_=>w}; let b=if false {1} else {w}; let c=0..w:2147483647; verify(a==1 && b==w && c.len()==2);}',
    "nested_constraints": 'fn main(){let xs=[|v:{:}|, |v:{1:[2]}|]; verify(xs[0].v.len()==0 && xs[1].v[1]==[2]);}',
    "condition_return": 'fn f()->i32{if {return 9;} {false} else {true}} fn main(){verify(f()==9);}',
    "elif_return": 'fn f(b:bool)->i32{if b {3} elif {return 9;} {4} else {5}} fn main(){verify(f(true)==3 && f(false)==9);}',
    "guard_return": 'fn f()->i32{match 1 {_ if {return 2;}=>false, _=>3}} fn main(){verify(f()==2);}',
    "while_return": 'fn f()->i32{while {return 4;} {}} fn main(){verify(f()==4);}',
    "while_true": 'fn f()->i32{while true {return 5;}} fn main(){verify(f()==5);}',
    "for_return": 'fn f()->i32{for x in {return 7;} {}} fn main(){verify(f()==7);}',
    "dead_break": 'fn f()->i32{loop {return 6; break;}} fn main(){verify(f()==6);}',
    "aggregate_roots": '''
        fn allocate()->str {var i=0; while i<1500 {let s=i.to_str(); i+=1;} "尾"}
        fn join(a:(str,list<str>), b:str)->str {a.0+a.1[0]+b}
        fn main(){let p=("首",["中"]); verify(join(p,allocate())=="首中尾");
            let r=|nested:(p,), label:"值"|; allocate(); verify(r.nested.0.1[0]=="中");}
    ''',
    "partially_built_roots": '''
        struct S {a:str,b:str}
        enum E {Pair(str,str)}
        fn allocate()->str {var i=0; while i<1500 {let s=i.to_str(); i+=1;} "后"}
        fn main(){let s=S{a:"前",b:allocate()}; verify(s.a=="前" && s.b=="后");
            let e=E::Pair("前",allocate()); let xs=["前",allocate()];
            verify(xs==["前","后"]); verify(match e {E::Pair(a,b)=>a+b}=="前后");}
    ''',
    "hash_keys": '''
        enum Key {Point |x:f64,y:f64|, Label(str,)}
        fn main(){let n=0.0/0.0; let d={Key::Point |x:n,y:0.0|:1};
            d[Key::Point |y:-0.0,x:n|]=2; verify(d.len()==1);
            verify(d[Key::Point |x:n,y:0.0|]==2); let clone=d.clone();
            d.remove(Key::Point |x:n,y:0.0|); verify(d.len()==0 && clone.len()==1);
            clone[Key::Label("x",)]=3; verify(clone.values()==[2,3]);}
    ''',
    "hash_resize": '''
        fn main(){let d:dict<|id:i32,group:i32|,i32>={:}; var i=0;
            while i<1500 {d[|group:i%7,id:i|]=i*2; i+=1;}
            i=0; while i<1500 {verify(d[|id:i,group:i%7|]==i*2); i+=1;}
            d.remove(|id:100,group:2|); verify(!d.contains(|group:2,id:100|));
            d[|id:100,group:2|]=9; let keys=d.keys(); verify(keys[1499].id==100);}
    ''',
}

INVALID = {
    "folded_zero_step": 'fn main(){let xs=0..0:(2*3-6);}',
    "folded_min_remainder": 'fn main(){let xs=0..0:(-2147483648 % -1);}',
    "unconstrained_nested": 'fn main(){let xs=[[],[]];}',
    "mixed_nested": 'fn main(){let xs=[|x:[1]|,|x:[true]|];}',
    "mixed_branches": 'fn main(){let xs=match 0 {0=>[],_=>[1],2=>[true]};}',
    "escape_scope": 'fn main(){let x=if true {let local=[1];local} else {[]}; let y=local;}',
    "empty_after_binding": 'fn main(){let xs=[];xs.push(1);}',
    "reachable_break": 'fn f(b:bool)->i32{loop {if b {break;} return 1;}} fn main(){}',
}

PANICS = {
    "fold_preserves_overflow": 'fn main(){let xs=0..0:(0*(2147483647+1));}',
    "fold_preserves_division": 'fn main(){let xs=0..0:(0*(1/0));}',
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=base.ROOT / "build/gibc.exe")
    parser.add_argument("--runtime", type=Path, default=base.ROOT / "build/libgib_runtime.a")
    parser.add_argument("--work", type=Path, default=base.ROOT / ".cache/completeness-acceptance")
    args = parser.parse_args()
    compiler, runtime, work = args.compiler.resolve(), args.runtime.resolve(), args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    normal = dict(os.environ)
    normal.pop("GIB_GC_STRESS", None)
    stress = {**normal, "GIB_GC_STRESS": "1"}
    base.verify(compiler, runtime, work / "m6", environment=stress)
    for mode, environment in (("normal", normal), ("stress", stress)):
        destination = work / mode
        destination.mkdir(exist_ok=True)
        for name, source in VALID.items():
            base.execute(name, base.VERIFY + source, compiler, runtime, destination, environment=environment)
        for name, source in PANICS.items():
            base.execute(name, source, compiler, runtime, destination, expected=1, environment=environment)
        source = (base.ROOT / "examples/m7.1.gib").read_text(encoding="utf-8")
        original, _ = source.rsplit("}", 1)
        checks = 'verify(result.0=="保留：19999" && result.1==["保留"]);'
        base.execute("m7.1", base.VERIFY + original + checks + "}", compiler, runtime, destination,
                     environment=environment, heap_limit=200 if mode == "stress" else 2048)
        print(f"通过 {mode}：{len(VALID)} 个语义场景、{len(PANICS)} 个错误路径及 M7.1", flush=True)
    for name, source in INVALID.items():
        path = work / f"invalid_{name}.gib"
        path.write_text(source, encoding="utf-8")
        for mode in ("--check", "--ir"):
            result = subprocess.run([str(compiler), mode, str(path)], capture_output=True, timeout=10)
            if result.returncode == 0 or result.stdout:
                raise RuntimeError(f"静态错误 {name}/{mode} 未被拒绝或发布了输出")
    executable = work / "check_gc.exe"
    base.command(["clang++", "-std=c++17", "-O2", "-Iruntime", base.ROOT / "scripts/check_gc.cpp", runtime, "-o", executable])
    result = subprocess.run([str(executable)], capture_output=True, timeout=10, env=stress)
    if result.returncode:
        raise RuntimeError("C ABI 根帧与回收数量验收失败")
    print(f"通过额外 {len(INVALID)} 个静态错误及 C ABI 回收验收。")


if __name__ == "__main__":
    main()
