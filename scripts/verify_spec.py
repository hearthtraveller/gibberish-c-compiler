"""按设计决议验收语义组合，断言状态与退出码，不比较展示文案。"""

import argparse
import os
from pathlib import Path
import subprocess
import sys

import verify_m6 as base


VALID = {
    "qualified_methods": '''
        struct S {x:i32, items:list<i32>}
        impl S {
            fn new()->S {S{x:7,items:[]}}
            fn add(self,var n:i32)->i32 {n+=1;self.items.push(n);self.x+n}
            fn reset(var self){self=S{x:9,items:[]};self.x=10;}
        }
        fn main(){let s=S::new();verify(s.add(1)==S::add(s,1));S::reset(s);
            verify(s.x==7 && s.items==[2,2]);}
    ''',
    "initializer_exits": '''
        fn choose(b:bool)->i32 {if b {let ignored={return 1;};false} else {2}}
        fn assign(b:bool)->i32 {var x=0;if b {x={return 3;};false} else {4}}
        fn main(){verify(choose(true)==1 && choose(false)==2);verify(assign(true)==3 && assign(false)==4);}
    ''',
    "construction_exits": '''
        struct S{x:i32}
        enum E {Item(i32,)}
        fn choose(n:i32)->i32 {
            if n==0 {let x:list<i32>=[{return 1;}];false}
            elif n==1 {let x:dict<i32,str>={{return 2;}:"s"};false}
            elif n==2 {let x:(i32,)=({return 3;},);false}
            elif n==3 {let x=|value:{return 4;}|;false}
            elif n==4 {let x=S{x:{return 5;}};false}
            elif n==5 {let x=E::Item({return 6;},);false}
            else {7}
        }
        fn main(){for i in 0..7 {verify(choose(i)==i+1);}}
    ''',
    "target_exits": '''
        struct S{x:i32}
        impl S{fn value(self)->i32{self.x}}
        fn make(n:i32)->S{S{x:n}}
        fn index(b:bool)->i32{let xs=[0];if b {xs[{return 1;}]=9;false}else{2}}
        fn receiver(b:bool)->i32{if b {let x=make({return 3;}).value();false}else{4}}
        fn main(){verify(index(true)==1 && index(false)==2);verify(receiver(true)==3 && receiver(false)==4);}
    ''',
    "typed_exits": '''
        fn number(n:i32)->i32{n}
        fn rows(n:i32)->list<(i32,i32)>{[(n,n)]}
        fn pair(n:i32)->(i32,i32){(n,n)}
        fn f(n:i32)->i32{
            if n==0 {let x=number({return 1;})..3;false}
            elif n==1 {for (a,b) in rows({return 2;}) {} false}
            elif n==2 {let x=match pair({return 3;}) {(a,b)=>a+b};false}
            elif n==3 {let x=(({return 4;}) as list<i32>).len();false}
            else {let x=({return 5;})..3;false}}
        fn main(){for i in 0..5 {verify(f(i)==i+1);}}
    ''',
    "loop_exits": '''
        fn f(n:i32)->i32 {if n==0 {while {return 1;} {} false}
            elif n==1 {for x in {return 2;} {} false}
            elif n==2 {loop {return 3;} false}
            else {while true {return 4;} false}}
        fn main(){for i in 0..4 {verify(f(i)==i+1);}
            var n=0;for i in 0..3 {let ignored=[{continue;}];n+=1;}verify(n==0);
            loop {let ignored=({break;},);n+=1;}verify(n==0);}
    ''',
    "short_circuit_exits": '''
        fn f(b:bool)->bool{let x=b || {return true;};false}
        fn g(b:bool)->bool{let x=b && {return false;};true}
        fn main(){verify(!f(true) && f(false) && g(false) && !g(true));
            verify(true || 1/0==0);verify(!(false && 2147483647+1==0));}
    ''',
    "match_evaluation": '''
        fn mark(xs:list<i32>,n:i32)->i32{xs.push(n);n}
        fn guard(b:bool)->i32{match 1 {_ if {let x={return 4;};true}=>false,_=>5}}
        fn main(){let effects:list<i32>=[];
            let n=match mark(effects,2) {1=>0,x if mark(effects,3)==0=>0,x=>x};
            verify(n==2 && effects==[2,3]);verify(guard(true)==4);
            let outer=9;let selected=match 3 {outer=>outer};verify(outer==9 && selected==3);}
    ''',
    "branch_values": '''
        fn choose(n:i32)->i32{if n<0 {return -1;} elif n==0 {0} else {n}}
        fn main(){verify(choose(-3)==-1 && choose(0)==0 && choose(4)==4);
            let unit=if true {};verify(unit==());let block={let n=3;n+2};verify(block==5);
            let empty={};let entries:dict<i32,i32>={:};verify(empty==() && entries.len()==0);}
    ''',
    "pattern_bindings": '''
        struct P{x:i32, y:i32}
        fn produce(xs:list<i32>)->(P,str){xs.push(1);(P{x:2,y:3},"label")}
        fn main(){let effects:list<i32>=[];
            var (P{x:left,y:_},label)=produce(effects);left+=1;label="new";
            let _=produce(effects);verify(left==3 && label=="new" && effects==[1,1]);
            let Empty=8;let n=match 5 {Empty=>Empty};verify(n==5 && Empty==8);}
    ''',
    "variant_shapes": '''
        enum E{Zero(),Unit((),),One(i32,),Pair(i32,str),Named |name:str|,Empty |:|}
        fn main(){let values=[E::Zero(),E::Unit((),),E::One(3,),E::Pair(4,"s"),E::Named |name:"x"|,E::Empty |:|];
            var total=0;for e in values {total+=match e {E::Zero()=>1,E::Unit(_,) =>1,E::One(n,)=>n,
                E::Pair(n,_)=>n,E::Named |name|=>name.len(),E::Empty |:|=>1};} verify(total==11);
            let nested=|pos:|x:1,y:2|,|;let |pos:|x,y|,|=nested;verify(x+y==3);}
    ''',
    "trailing_commas": '''
        struct S{x:i32,}
        enum E{Value(i32,),Named |x:i32,|,}
        impl S{fn add(self,n:i32,)->i32{self.x+n}}
        fn identity(n:i32,)->i32{n}
        fn main(){let s=S{x:1,};let e=E::Named |x:2,|;
            let n=match e {E::Named |x,|=>x,_=>0,};verify(s.add(identity(n,),)==3);
            let xs:list<i32,>=[1,2,];let d:dict<i32,str,>={1:"a",};verify(xs.len()==2 && d[1]=="a");}
    ''',
    "shallow_values": '''
        enum E{Items(list<i32>,)}
        fn main(){let xs=[1];let pair=(xs,);let record=|items:xs|;let e=E::Items(xs,);
            pair.0.push(2);record.items[0]=3;let E::Items(items,)=e;items.push(4);verify(xs==[3,2,4]);
            let d={1:xs};let keys=d.keys();let vals=d.values();d[2]=[9];vals[0].push(5);
            verify(keys==[1] && vals.len()==1 && d[1]==[3,2,4,5]);vals[0]=[0];verify(d[1]==[3,2,4,5]);
            let clone=d.clone();clone.remove(1);verify(d.len()==2);}
    ''',
    "live_iteration": '''
        fn main(){let xs=[1,2,3];var sum=0;for x in xs {if x==1 {xs[1]=9;}sum+=x;}verify(sum==13);
            let d={1:2,3:4};var values=0;for pair in d {d[pair.0]=pair.1+1;values+=pair.1;}
            verify(values==6 && d.values()==[3,5]);let empty:list<i32>=[];for x in empty {} empty.push(1);verify(empty==[1]);}
    ''',
    "content_comparison": '''
        struct Node{children:list<Node>, value:i32}
        fn main(){let a=Node{children:[],value:1};a.children.push(a);
            let b=Node{children:[],value:1};let c=Node{children:[],value:1};b.children.push(c);c.children.push(b);
            verify(a==b);c.value=2;verify(a!=b);let n=0.0/0.0;let xs=[n];verify(xs!=xs);
            verify({1:2,3:4}=={3:4,1:2});verify({1:2}!={2:2});}
    ''',
    "structural_keys": '''
        enum Key{At |p:(f64,char)|,Empty()}
        fn main(){let n=0.0/0.0;let d={Key::At |p:(n,'x')|:1};d[Key::At |p:(n,'x')|]=2;
            verify(d.len()==1 && d[Key::At |p:(n,'x')|]==2);
            let zeros={(0.0,):1};zeros[(-0.0,)]=2;verify(zeros.len()==1);let units={():1};verify(units[()]==1);}
    ''',
    "numeric_patterns": '''
        fn main(){let min=-2147483648;let n=match min {-2147483648=>1,_=>0};verify(n==1);
            let wide:i64=-9223372036854775808;verify(match wide {-9223372036854775808=>true,_=>false});
            verify(match -2.5 {-2.5=>true,_=>false});let zero:u32=0;verify(match zero {-0=>true,_=>false});}
    ''',
    "ranges": '''
        fn edge(counts:list<i32>,slot:i32,value:i32)->i32{counts[slot]+=1;value}
        fn main(){let calls=[0,0,0];let xs=edge(calls,0,0)..=edge(calls,1,5):edge(calls,2,2);
            verify(calls==[1,1,1] && xs==[0,2,4]);xs.push(6);verify(xs==[0,2,4,6]);
            verify((5..0).len()==0);verify((5..=5:-1)==[5]);
            let lo:i64=-9223372036854775808;let hi:i64=9223372036854775807;
            let up=lo..=hi:hi;verify(up.len()==3 && up[0]==lo && up[1]==-1 && up[2]==hi-1);
            let down=hi..=lo:lo;verify(down.len()==2 && down[0]==hi && down[1]==-1);}
    ''',
    "assignment_order": '''
        struct S{rows:list<list<i32>>}
        impl S{fn rows(self,trace:list<i32>)->list<list<i32>>{trace.push(2);self.rows}}
        fn delta(s:S,trace:list<i32>)->i32{trace.push(1);s.rows[0][0]=20;2}
        fn at(trace:list<i32>)->i32{trace.push(3);0}
        fn main(){let trace:list<i32>=[];let s=S{rows:[[10]]};
            S::rows(s,trace)[at(trace)][0]+=delta(s,trace);verify(trace==[1,2,3] && s.rows[0][0]==22);}
    ''',
    "local_context": '''
        fn consume(xs:list<i64>)->i64{xs[0]}
        fn empty()->dict<str,list<i32>>{{:}}
        fn main(){let w:i64=2147483648;let xs=[(1,[]),(w,[2])];verify(xs[0].0==1 && xs[1].1==[2]);
            let r=if true {|items:[]|} else {|items:[1]|};verify(r.items.len()==0);
            let found=match 0 {0=>[],_=>[1]};verify(found.len()==0);verify(consume([2147483648])==w);
            let d=empty();d["x"]=[];verify(d["x"].len()==0);let ys=[[1]];let alias=ys as list<list<i32>>;alias[0].push(2);verify(ys[0]==[1,2]);}
    ''',
    "lexical_forms": r'''
        fn main(){let a=0xFF_AA;let b=1_000;let f=1.2_5e1_0;verify(a==65450 && b==1000 && f==12500000000.0);
            let pair=((1,2),(3,4));verify(pair.0.1==2 && pair.1.0==3);
            let xs:list<list<i32>>=[[1],];let ys:list<i32,>=[2,];verify(xs[0][0]+ys[0]==3);
            let s="A\n\u{1F642}\0";verify(s.len()==4 && s[2]=='🙂' && s[3]=='\0');}
    ''',
    "unit_and_empty_record": '''
        fn unit(x:())->(){x}
        fn record(x:|:|)->|:|{x}
        fn main(){let u=unit(());let r=record(|:|);let xs=[u];verify(xs[0]==() && r==|:|);
            let one:(i32,)=(7,);let (n,)=one;verify(n==7);}
    ''',
    "format_control": '''
        fn main(){let format="{}";error(format,1);if false {print("{} {}",1);}
            var n=0;loop{n+=1;if n==1 {continue;}break;}verify(n==2);}
    ''',
}

PANICS = {
    "nonexhaustive_match": 'fn main(){match true {false=>{}}}',
    "guard_miss": 'fn main(){let n=match 1 {_ if false=>2};}',
    "discarded_match": 'fn main(){let _=match 1 {0=>2};}',
    "empty_match": 'fn main(){let _=match [1] {};}',
    "alias_list_mutation": 'fn push(xs:list<i32>){xs.push(2);} fn main(){let xs=[1];for x in xs {push(xs);}}',
    "alias_dict_mutation": 'fn main(){let d={1:2};let alias=d;for (k,v) in d {alias.remove(k);}}',
    "unsigned_negation": 'fn main(){let n:u32=1;let x=-n;}',
    "runtime_format": 'fn main(){let fmt="{} {}";print(fmt,1);}',
}

INVALID = {
    "ternary": 'fn main(){let x=true?1:2;}',
    "method_missing_receiver": 'struct S{x:i32} impl S{fn get(self)->i32{self.x}} fn main(){S::get();}',
    "method_receiver_type": 'struct S{x:i32} impl S{fn get(self)->i32{self.x}} fn main(){S::get(1);}',
    "associated_dot": 'struct S{x:i32} impl S{fn create()->S{S{x:0}}} fn main(){let s=S{x:1};s.create();}',
    "immutable_receiver": 'struct S{x:i32} impl S{fn bad(self){self=S{x:0};}} fn main(){}',
    "conditional_types": 'fn main(){let x=if true {1} else {false};}',
    "implicit_else": 'fn main(){let x=if true {1};}',
    "match_types": 'fn main(){let x=match 1 {0=>1,_=>false};}',
    "guard_type": 'fn main(){let x=match 1 {n if 1=>n};}',
    "refutable_for": 'fn main(){for (1,x) in [(1,2)] {}}',
    "duplicate_nested_binding": 'fn main(){let (x,(x,))=(1,(2,));}',
    "enum_unqualified": 'enum E{A()} fn main(){let x=A();}',
    "variant_no_parentheses": 'enum E{A()} fn main(){let x=E::A;}',
    "variant_no_comma": 'enum E{A(i32,)} fn main(){let x=E::A(1);}',
    "variant_direct_field": 'enum E{A |x:i32|} fn main(){let x=E::A |x:1|;let y=x.x;}',
    "or_pattern": 'fn main(){let x=match 1 {1|2=>3,_=>4};}',
    "negative_unsigned_pattern": 'fn main(){let x:u32=0;match x {-1=>{},_=>{}}}',
    "record_field_mutation": 'fn main(){var r=|x:1|;r.x=2;}',
    "tuple_iteration": 'fn main(){for x in (1,2) {}}',
    "record_iteration": 'fn main(){for x in |a:1| {}}',
    "mutable_nested_key": 'fn main(){let d:dict<(list<i32>,),str>={:};}',
    "mutable_enum_key": 'enum E{A(),B(list<i32>,)} fn main(){let d={E::A():1};}',
    "const_declaration": 'fn main(){const x=1;}',
    "parameter_mutation": 'fn f(x:i32){x=2;} fn main(){}',
    "element_cast": 'fn main(){let x=[1] as list<i64>;}',
    "unknown_empty": 'fn main(){let x=[];}',
    "literal_overflow": 'fn main(){let x=2147483648;}',
    "zero_step": 'fn main(){let x=1..2:(2-2);}',
    "hex_tuple_index": 'fn main(){let x=(1,);let n=x.0x0;}',
    "bad_separator": 'fn main(){let x=1__0;}',
    "bad_escape": r'fn main(){let x="\q";}',
    "bad_unicode_scalar": r'fn main(){let x="\u{D800}";}',
    "chained_comparison": 'fn main(){let x=1<2==true;}',
    "missing_arm_comma": 'fn main(){let x=match 1 {1=>{} _=>{}};}',
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=base.ROOT / "build/gibc.exe")
    parser.add_argument("--runtime", type=Path, default=base.ROOT / "build/libgib_runtime.a")
    parser.add_argument("--work", type=Path, default=base.ROOT / ".cache/spec-acceptance")
    parser.add_argument("--all", action="store_true", help="同时运行既有阶段、输入与回收验收")
    args = parser.parse_args()
    compiler, runtime, work = args.compiler.resolve(), args.runtime.resolve(), args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    normal = dict(os.environ)
    normal.pop("GIB_GC_STRESS", None)
    for mode, environment in (("normal", normal), ("stress", {**normal, "GIB_GC_STRESS": "1"})):
        target = work / mode
        target.mkdir(exist_ok=True)
        for name, source in VALID.items():
            base.execute(name, base.VERIFY + source, compiler, runtime, target, environment=environment)
        for name, source in PANICS.items():
            base.execute(name, source, compiler, runtime, target, expected=1, environment=environment)
        print(f"通过 {mode}：{len(VALID)} 个语义组合、{len(PANICS)} 个错误路径", flush=True)
    for name, source in INVALID.items():
        path = work / f"invalid_{name}.gib"
        path.write_text(source, encoding="utf-8")
        for flag in ("--check", "--ir"):
            result = subprocess.run([str(compiler), flag, str(path)], capture_output=True, timeout=10)
            if result.returncode == 0 or result.stdout:
                raise RuntimeError(f"规范错误 {name}/{flag} 未被拒绝或发布了输出")
    print(f"通过 {len(INVALID)} 个静态拒绝场景。", flush=True)
    if args.all:
        for script in ("verify_completeness.py", "verify_input.py"):
            result = subprocess.run([
                sys.executable, str(base.ROOT / "scripts" / script),
                "--compiler", str(compiler), "--runtime", str(runtime),
                "--work", str(work / script.removesuffix(".py")),
            ], cwd=base.ROOT)
            if result.returncode:
                raise RuntimeError(f"既有验收 {script} 失败")


if __name__ == "__main__":
    main()
