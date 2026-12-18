"""验收按行输入、交互协议及 M8.1 笔记状态。"""

import argparse
import os
from pathlib import Path
import queue
import subprocess
import threading

import verify_m6 as base


CASES = {
    "empty_eof": ('''fn main(){let(a,s)=input();verify(!a && s=="");let(b,t)=input();verify(!b && t=="");}''', b""),
    "blank_and_tail": ('''fn main(){let(a,s)=input();let(b,t)=input();let(c,u)=input();verify(a && s=="" && b && t=="尾行" && !c && u=="");}''', "\n尾行".encode()),
    "line_endings": ('''fn main(){let(a,s)=input();let(b,t)=input();let(c,u)=input();let(d,v)=input();verify(a && b && c && d && s=="甲" && t=="" && u=="乙" && v=="丙");let(e,w)=input();verify(!e && w=="");}''', "甲\r\n\r乙\n丙\r".encode()),
    "unicode_nul": (r'''fn main(){let(ok,s)=input();verify(ok && s.len()==5 && s[2]=='🙂' && s[3]=='\0' && s[4]=='\u{1a}');}''', "中文🙂\0\x1a\n".encode()),
    "literal_prompt": ('''fn main(){let(ok,s)=input("{} 提示🙂");verify(ok && s=="值");}''', "值\n".encode()),
    "context": ('''fn main(){let p=if true {input()} else {(false,"")};verify(p.0 && p.1=="x");}''', b"x\n"),
    "long_line": ('''fn main(){let(ok,s)=input();verify(ok && s.len()==10000 && s[9999]=='界');}''', ("界" * 10000 + "\n").encode()),
    "input_gc": ('''fn churn(){var i=0;while i<2000 {let s=i.to_str();i+=1;}} fn main(){let(ok,s)=input();churn();verify(ok && s=="保留🙂");var n=0;loop{let(more,line)=input();if !more {break;}verify(line=="x");n+=1;}verify(n==3000);}''', "保留🙂\n".encode() + b"x\n" * 3000),
}

INVALID = {
    "prompt_type": "fn main(){let x=input(1);}",
    "arity": 'fn main(){let x=input("a","b");}',
    "binding_type": 'fn main(){let x:str=input();}',
    "reserved": 'fn input()->str{"x"} fn main(){}',
}

TRANSCRIPT = """help

add|学习计划|阅读语法，编写示例。|学习,编程,学习
add|购物清单|牛奶、面包|生活
add|临时想法||草稿
list
edit|2|阅读清单|读完编译原理第一章。|学习,阅读
archive|1
find|语法
tag|阅读
list
restore|1
delete|3
delete|99
edit|abc|错误编号|不应修改笔记|
add||空标题应被拒绝|
find|语法
tag|学习
stats
export
quit
delete|1
""".encode()


def notebook(checks):
    source = (base.ROOT / "examples/m8.1.gib").read_text(encoding="utf-8")
    original, _ = source.rsplit("}", 1)
    return base.VERIFY + original + checks + "\n}"


def live_dialog(executable, environment):
    child = subprocess.Popen([str(executable)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, env=environment)
    ready = queue.Queue()
    reader = threading.Thread(target=lambda: ready.put(child.stdout.read(1)), daemon=True)
    reader.start()
    try:
        first = ready.get(timeout=5)
        if not first:
            raise RuntimeError("输入前未刷新提示输出")
        out, err = child.communicate("现场🙂\n".encode(), timeout=10)
        if child.returncode:
            raise RuntimeError(f"分步交互失败：{child.returncode}")
    finally:
        if child.poll() is None:
            child.kill()
            child.communicate()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=base.ROOT / "build/gibc.exe")
    parser.add_argument("--runtime", type=Path, default=base.ROOT / "build/libgib_runtime.a")
    parser.add_argument("--work", type=Path, default=base.ROOT / ".cache/input-acceptance")
    args = parser.parse_args()
    compiler, runtime, work = args.compiler.resolve(), args.runtime.resolve(), args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    normal = dict(os.environ)
    normal.pop("GIB_GC_STRESS", None)
    for mode, environment in (("normal", normal), ("stress", {**normal, "GIB_GC_STRESS": "1"})):
        target = work / mode
        target.mkdir(exist_ok=True)
        for name, (source, data) in CASES.items():
            base.execute(name, base.VERIFY + source, compiler, runtime, target, stdin_data=data, environment=environment)
        for index, data in enumerate((b"\xff\n", b"\xe4\xb8", b"\xed\xa0\x80\n")):
            base.execute(f"invalid_utf8_{index}", "fn main(){let p=input();}", compiler, runtime, target,
                         expected=1, stdin_data=data, environment=environment)
        checks = '''verify(book.notes.keys()==[1,2] && book.next_id==4);
            let s=book.summary();verify(s.active==2 && s.archived==0 && s.characters==20);
            verify(book.select("","学习",false)==[1,2]);'''
        base.execute("m8_quit", notebook(checks), compiler, runtime, target, stdin_data=TRANSCRIPT, environment=environment)
        checks = 'verify(book.notes.keys()==[1] && book.notes[1].title=="尾行");'
        base.execute("m8_eof", notebook(checks), compiler, runtime, target,
                     stdin_data="\nunknown\nadd|尾行|正文|标签".encode(), environment=environment)
        base.execute("m8_empty", notebook('verify(book.notes.len()==0 && book.next_id==1);'), compiler, runtime, target,
                     environment=environment)
        dialog = 'fn main(){let(ok,s)=input("提示🙂> ");verify(ok && s=="现场🙂");}'
        base.execute("dialog", base.VERIFY + dialog, compiler, runtime, target,
                     stdin_data="现场🙂\n".encode(), environment=environment)
        for level in ("O0", "O2"):
            live_dialog(target / f"dialog.{level}.exe", environment)
        print(f"通过 {mode}：输入、M8.1 状态及分步交互", flush=True)
    for name, source in INVALID.items():
        path = work / f"invalid_{name}.gib"
        path.write_text(source, encoding="utf-8")
        for flag in ("--check", "--ir"):
            result = subprocess.run([str(compiler), flag, str(path)], capture_output=True, timeout=10)
            if result.returncode == 0 or result.stdout:
                raise RuntimeError(f"静态输入错误 {name}/{flag} 未被拒绝")
    if os.name == "nt":
        executable = work / "check_input_console.exe"
        base.command(["clang++", "-std=c++17", "-Iruntime", base.ROOT / "scripts/check_input_console.cpp", runtime, "-o", executable])
        startup = subprocess.STARTUPINFO()
        startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 0
        result = subprocess.run([str(executable)], capture_output=True, timeout=10,
                                creationflags=subprocess.CREATE_NEW_CONSOLE, startupinfo=startup)
        if result.returncode:
            raise RuntimeError(f"Windows 控制台 Unicode 验收失败：{result.returncode} {result.stderr!r}")
        result = subprocess.run([str(executable), "closed-input"], input=b"", capture_output=True, timeout=10)
        if result.returncode != 1:
            raise RuntimeError("输入读取失败未转为运行时错误")
        print("通过 Windows 控制台 Unicode、空行、Ctrl+Z 和代码页保持验收")
    print("输入及交互式笔记本验收通过。")


if __name__ == "__main__":
    main()
