#!/usr/bin/env python3
"""Independent integration checks for additive NOD3 general-purpose frontend."""
from __future__ import annotations
import os, pathlib, shutil, subprocess, sys, tempfile, time
ROOT = pathlib.Path(__file__).resolve().parents[1]
COMPILER = ROOT / 'build_general' / ('nod3c.exe' if os.name=='nt' else 'nod3c')
TIMEOUT = int(os.environ.get('NOD3_TEST_TIMEOUT', '60'))
# CI #22: std imports in temp-dir sources must not depend on the
# process cwd (the cwd fallback failed on Windows). Pin NOD3_HOME to
# the repo root for every subprocess; the resolver also tries
# exe-relative roots before cwd.
ENV = {**os.environ, 'NOD3_HOME': str(ROOT)}

def cc_command(source, output):
    """Portable C11 compile command: $CC, else cc/gcc/clang, else MSVC cl."""
    cc = os.environ.get('CC') or next(
        (c for c in ('cc', 'gcc', 'clang', 'cl') if shutil.which(c)), None)
    assert cc, 'no C11 compiler found (set CC)'
    if pathlib.Path(cc).name.lower() in ('cl', 'cl.exe'):
        return [cc, '/nologo', '/O2', '/std:c11', '/W4',
                '/I' + str(ROOT / 'include'), source, '/Fe:' + str(output)]
    cmd = [cc, '-O2', '-std=c11', '-Wall', '-Wextra', '-Werror',
           '-I' + str(ROOT / 'include'), source, '-o', output]
    if os.name != 'nt':
        cmd.append('-lm')
        cmd.append('-ldl') if sys.platform.startswith('linux') else None  # M14 packs
    else:
        cmd.append('-lws2_32')  # M10 sockets (MSVC: runtime pragma)
    return cmd

TIMING = os.environ.get('NOD3_TEST_TIMING') == '1'

def run(cmd, *, cwd=ROOT, timeout=TIMEOUT, phase='run', name='?'):
    # CI #21: a bare TimeoutExpired did not say whether nod3c, the C
    # compiler or the program itself hung. Label every phase and, with
    # NOD3_TEST_TIMING=1, print per-phase seconds so slow tests are
    # visible before they cross the timeout on a slower runner.
    started = time.monotonic()
    try:
        result = subprocess.run([str(x) for x in cmd], cwd=cwd, env=ENV, text=True,
                              encoding='utf-8', errors='replace',
                              capture_output=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        raise AssertionError(
            f'{name}: phase {phase} timed out after {timeout}s: {cmd}')
    if TIMING:
        print(f'timing {name} {phase} {time.monotonic()-started:.2f}s',
              flush=True)
    return result

def test_compile(src: str, temp: pathlib.Path, name: str,
                 expected_stdout: str | None = '',
                 expected_fail: str | None = None,
                 stdin_file: str | None = None,
                 runtime_fail: str | None = None,
                 cli_args: tuple[str, ...] = (), expected_exit: int = 0):
    source = temp/(name+'.n3'); c = temp/(name+'.c'); exe=temp/(name+'.exe')
    source.write_text(src, encoding='utf8')
    p=run([COMPILER,'--general',source,c],phase='nod3c',name=name)
    if expected_fail is not None:
        assert p.returncode!=0, (name, 'ACCEPTED INVALID SOURCE',p.stdout,p.stderr)
        assert expected_fail in p.stderr, (name,p.stderr)
        assert not c.exists(), (name,'invalid source wrote C')
        return
    assert p.returncode==0 and c.exists(),(name,p.stdout,p.stderr)
    p=run(cc_command(c, exe),phase='cc',name=name)
    assert p.returncode==0,(name,'generated C failed to compile',p.stdout,p.stderr)
    if stdin_file:
        (temp/'sample.txt').write_text(stdin_file,encoding='utf8')
    p=run([exe,*cli_args],cwd=temp,phase='exec',name=name)
    if runtime_fail is not None:
        assert p.returncode!=0 and runtime_fail in p.stderr,(name,'runtime did not reject',p.stdout,p.stderr)
        return
    assert p.returncode==expected_exit,(name,'runtime failed',p.stdout,p.stderr)
    assert p.stdout==expected_stdout,(name,p.stdout,expected_stdout)

def main():
    COMPILER.parent.mkdir(exist_ok=True)
    p=run(cc_command(ROOT/'src/nod3c.c', COMPILER))
    assert p.returncode==0,('frontend compilation failed',p.stdout,p.stderr)
    tests=0
    with tempfile.TemporaryDirectory(prefix='n3g_tests_') as t:
        d=pathlib.Path(t)
        fixtures={
            'recursion_and_structures': (ROOT/'examples/general/recursive_and_collection.n3').read_text(), 'text_file': (ROOT/'examples/general/text_report.n3').read_text(),
        }
        test_compile(fixtures['recursion_and_structures'],d,'recursion_and_structures','fib7=13\ncounts 3 5\n');tests+=1
        test_compile(fixtures['text_file'],d,'text_file','red=3, blue=2\n',stdin_file='RED blue red green Blue red');tests+=1
        test_compile((ROOT/'examples/general/evaluation_order.n3').read_text(),d,'evaluation_order','first second third\n');tests+=1
        assert (d/'result.txt').read_text()=='red=3, blue=2';tests+=1
        cli=(ROOT/'examples/general/cli_summary.n3').read_text()
        test_compile(cli,d,'cli_no_args','usage: summary <file>\n',expected_exit=2);tests+=1
        test_compile(cli,d,'cli_with_args','file: sample.txt\nlines: 1\nbytes: 27\n',cli_args=('sample.txt',));tests+=1

        # Multi-module compilation: nested imports, cycles, duplicate imports and diagnostics.
        module_ex=(ROOT/'examples/general/mod_main.n3').read_text()
        (d/'lib').mkdir()
        (d/'lib/common.n3').write_text((ROOT/'examples/general/lib/common.n3').read_text())
        (d/'lib/text_utils.n3').write_text((ROOT/'examples/general/lib/text_utils.n3').read_text())
        test_compile(module_ex,d,'modules_nested','red 3 distinct 3\n');tests+=1
        test_compile('import "lib/common.n3"; import "lib/text_utils.n3";\n'+module_ex.split('\n',1)[1],d,'modules_repeated','red 3 distinct 3\n');tests+=1
        (d/'module_a.n3').write_text('import "module_b.n3";\nfn helper()->int{return 9;}\n')
        (d/'module_b.n3').write_text('import "module_a.n3";\nfn other()->int{return 3;}\n')
        test_compile('import "module_a.n3"; fn main(){print(helper()+other());}',d,'module_cycle','12\n');tests+=1
        test_compile('import "missing.n3"; fn main(){}',d,'modules_missing',expected_fail='cannot import source');tests+=1
        test_compile('import "../secret.n3"; fn main(){}',d,'modules_traversal',expected_fail='unsafe import path');tests+=1
        (d/'badmodule.n3').write_text('fn broken(){print(unknown_name);}')
        test_compile('import "badmodule.n3"; fn main(){}',d,'modules_invalid',expected_fail='badmodule.n3');tests+=1
        (d/'dup.n3').write_text('fn main(){}')
        test_compile('import "dup.n3"; fn main(){}',d,'modules_duplicate_function',expected_fail='duplicate function');tests+=1

        success=[
            ('mutual_recursion', 'fn even(n: int) -> bool {if(n==0){return true;}return odd(n-1);} fn odd(n: int)->bool {if(n==0){return false;}return even(n-1);} fn main(){print(even(10),odd(10));}', 'true false\n'),
            ('short_circuit','fn main(){let a = false and (1/0>1); assert(a == false);}', ''),
            ('short_circuit_or','fn main(){assert(true or (1 / 0 > 1));}', ''),
            ('nested_scopes','fn main(){var x=1;{let x=2;print(x);}print(x);}', '2\n1\n'),
            ('empty_list_map','fn main(){let xs=list();let m=map();print(len(xs),len(m),get(m,"no"));}', '0 0 nil\n'),
            ('branches_break_continue','fn main(){var k=0;var sum=0;while(k<9){k=k+1;if(k==4){continue;}if(k==7){break;}sum=sum+k;}print(sum);}', '17\n'),
            ('text_ops','fn main(){let xs=split("ab:BC:d",":");assert(len(xs)==3);print(join(xs,"+"),lower(xs[1]),contains("hello","ell"),slice("abcde",1,4));}', 'ab+BC+d bc true bcd\n'),
            ('str_lists','fn main(){let l=list("first","second");set(l,0,"new");print(l[0],l[1],type(l));}', 'new second list\n'),
            ('safe_math','fn main(){print(sqrt(16),abs(-3),floor(2.9),ceil(2.1),5%2);}', '4 3 2 3 1\n'),
            ('range_keys','fn main(){let xs=range(2,5);let obj=map();set(obj,"foo",10);set(obj,"bar",20);print(len(xs),xs[0],xs[2],join(keys(obj),"-"));}', '3 2 4 foo-bar\n'),
            ('conditional_return','fn f(n:int)->int{if(n>2){return 1;}else{return 2;}}fn main(){print(f(3),f(1));}', '1 2\n'),
            ('shadow_builtin_local','fn main(){var keys=[];push(keys,"b");push(keys,"a");for k in keys{print(k);}print(len(keys));}','b\na\n2\n'),
            ('shadow_builtin_param','fn f(keys){return keys+1;}fn main(){let m={"x":1};print(join(keys(m),","),f(41));}','x 42\n'),
            ('shadow_builtin_sugar','fn main(){var list=5;var set=7;var a=[1,2];a[0]=9;print(list,set,a[0],f"v={1+1}");}','5 7 9 v=2\n'),
            ('bare_if_while','fn main(){var i=0;var s=0;while i<5{i=i+1;if i%2==0{s=s+i;}else if i==3{s=s+100;}else{s=s+1;}}print(s);if (s>100) or (i==5){print("paren-first");}if {"k":true}["k"]{print("map");}}', '108\nparen-first\nmap\n'),
            ('closure_counter','fn main(){var n:int=0;let inc:fn=fn()->int{n=n+1;return n;};print(inc(),inc());n=100;print(inc());}', '1 2\n101\n'),
            ('closure_let_param','fn make(p:int)->fn{let base:int=p*2;return fn(x:int)->int{return x+base;};}fn main(){let f:fn=make(10);print(f(1),type(f),f);}', '21 fn <fn>\n'),
            ('closure_self_ref','fn heal(x:int)->int{return x+1;}fn main(){let a:fn=heal;let b:fn=heal;let fact:fn=fn(n:int)->int{if(n<=1){return 1;}return n*fact(n-1);};print(a==b,fact(5));}', 'true 120\n'),
            ('closure_nested_loop','fn main(){var fs:list=list();var i:int=0;while(i<3){var x:int=i*10;push(fs,fn()->int{x=x+1;return x;});i=i+1;}let a:fn=get(fs,0);let b:fn=get(fs,1);print(a(),b(),a());}', '1 11 2\n'),
            # M9 system builtins + declared capabilities with roots.
            ('system_fs_caps','capabilities file_read "data", file_write "data";fn main(){print(try_mkdir("data")["ok"]);print(try_write_text("data/a.txt","hi")["ok"]);print(len(try_list_dir("data")["value"]));print(try_stat("data/a.txt")["value"]["size"]);print(try_read_text("../secret")["error"]);print(try_remove_file("data/a.txt")["ok"],try_remove_dir("data")["ok"]);}', 'true\ntrue\n1\n2\ncapability_denied\ntrue true\n'),
            ('system_env_time','capabilities env, process, file_read;fn main(){print(try_set_env("NOD3_REG_X","1")["ok"],env("NOD3_REG_X"));print(try_set_env("NOD3_REG_X","")["ok"],env("NOD3_REG_X"));print(len(try_cwd()["value"])>0,now_epoch()>0,monotonic()>=0,getpid()>0);sleep_ms(1);print(try_run(list("hostname"),10000)["value"]["exit"]);}', 'true 1\ntrue nil\ntrue true true true\n0\n'),
            ('system_legacy_full','fn main(){print(try_mkdir("legacy_dir")["ok"],try_remove_dir("legacy_dir")["ok"]);}', 'true true\n'),
            ('system_network_declared','capabilities network;fn main(){print(1);}', '1\n'),
            # M10 network: deterministic validation errors, no peer.
            ('network_errors','capabilities network;fn main(){print(try_tcp_connect("bad host!",80,1000)["error"]);print(try_tcp_connect("127.0.0.1",0,1000)["error"]);print(try_tcp_connect("127.0.0.1",80,0)["error"]);print(try_tcp_send(999999,"x",1000)["error"]);print(try_tcp_recv(999999,16,1000)["error"]);print(try_tcp_close(999999)["error"]);}', 'invalid_host\ninvalid_port\ninvalid_timeout\ninvalid_handle\ninvalid_handle\ninvalid_handle\n'),
            ('network_legacy_validation','fn main(){print(try_tcp_connect("",80,1000)["error"]);}', 'invalid_host\n'),
            # M13 binary I/O + TCP server deterministic surface.
            ('binary_bytes_caps','capabilities file_read ".", file_write ".";fn main(){print(try_write_bytes("b.dat",list(0,255,10))["value"]);let r:map=try_read_bytes("b.dat");print(r["ok"],r["value"][0],r["value"][1],r["value"][2]);print(try_write_bytes("b.dat",list(256))["error"]);print(try_read_bytes("b.dat")["value"][1]);print(try_read_bytes("../b.dat")["error"]);}', '3\ntrue 0 255 10\ninvalid_byte\n255\ncapability_denied\n'),
            # M13 blocco 3: numeric builtins, merge sort, test framework.
            ('math_builtins','fn r12(x:num)->num{return floor(x*1000000000000+0.5)/1000000000000;}fn main(){print(r12(sin(1.5707963267948966)),r12(cos(3.141592653589793)),r12(asin(0.5)),r12(atan2(1,-1)));print(r12(sinh(1)),r12(tanh(100)),r12(log(2.718281828459045)),r12(log10(1000)),r12(exp(1)));print(pow(2,10),pow(-2,3),pow(0,0),r12(pow(9,0.5)),exp(-1000));}', '1 -1 0.523598775598 2.356194490192\n1.175201193644 1 1 3 2.718281828459\n1024 -8 1 3 0\n'),
            ('sort_merge','import "std/sort.n3";fn main(){let xs=list(7,3,9,3,1,8,-2,0);let s=sort_num(xs);print(s[0],s[3],s[7],xs[0],is_sorted_num(s));let d=sort_num_desc(xs);print(d[0],d[7]);let w=sort_str(list("pear","apple","kiwi","apple"));print(w[0],w[3],is_sorted_str(w));var big=list();var state=123456789;var i=0;while(i<5000){state=(state*48271)%2147483647;push(big,state%1000);i=i+1;}let bs=sort_num(big);var checksum=0;i=0;while(i<len(bs)){let v:int=bs[i];checksum=(checksum+v*(i+1))%1000000007;i=i+1;}print(len(bs),is_sorted_num(bs),checksum);}', '-2 3 9 7 true\n9 -2\napple pear true\n5000 true 281616686\n'),
            ('test_framework','import "std/test.n3";fn main(){let t:map=test_suite("demo");test_assert(t,"one plus one",1+1==2);test_assert_eq(t,"greeting","hi","hi");test_assert_near(t,"sqrt2",sqrt(2),1.414213562373,0.000000001);print("failures",test_summary(t));}', 'ok one plus one\nok greeting\nok sqrt2\ndemo: 3 passed, 0 failed\nfailures 0\n'),
            # Clipboard builtin (100th): result map on General, arity
            # checked; PE64 rejection is covered by the parity/emu
            # gates. try_arr_create after it in enum order guards the
            # id-shift regression (names table without enum entry).
            ('gfx_clipboard_result','capabilities graphics;fn main(){let r:map=try_gfx_clipboard(9999,"get","");print(r["ok"],r["error"]);let a:map=try_arr_create(2,2,0);print(a["ok"],type(a));}', 'false invalid_handle\ntrue map\n'),
            ('network_server_errors','capabilities network;fn main(){print(try_tcp_listen("bad host!",0)["error"]);print(try_tcp_listen("127.0.0.1",65536)["error"]);print(try_tcp_accept(999999,1000)["error"]);let l:map=try_tcp_listen("127.0.0.1",0);print(l["ok"],l["value"]["port"]>0);print(try_tcp_accept(l["value"]["handle"],200)["error"]);print(try_tcp_send(l["value"]["handle"],"x",1000)["error"]);print(try_tcp_close(l["value"]["handle"])["ok"]);print(try_tcp_close(l["value"]["handle"])["error"]);}', 'invalid_host\ninvalid_port\ninvalid_handle\ntrue true\ntimeout\ninvalid_handle\ntrue\ninvalid_handle\n'),
        ]
        for name,src,expect in success:
            test_compile(src,d,name,expect);tests+=1
        negative=[
            ('undefined','fn main(){print(missing);}', 'unknown variable'),
            ('badname','fn main(){var bad-name=1;}',"expected '='"),
            ('reserved','fn main(){let for=1;}', 'reserved identifier'),
            ('shadow_top_fn_reserved','fn keys(m){return m;}fn main(){print(1);}', 'reserved identifier'),
            ('bad_type','fn main(){let x: imaginary=1;}', 'unknown type'),
            ('immutable','fn main(){let a=1;a=2;}', 'immutable let'),
            ('duplicate','fn main(){var a=1;let a=2;}', 'duplicate local'),
            ('missing_fn','fn other(){return 0;}', 'required: fn main()'),
            ('wrong_arity','fn foo(a){} fn main(){foo();}', 'wrong function arity'),
            ('missing_brace','fn main(){while(true){print("x");}', 'unterminated function'),
            ('break','fn main(){break;}', 'break outside loop'),
            ('bad_lex','fn main(){print($);}', 'unexpected character'),
            ('unsupported_legacy','fn main(){type Foo = 2;}', 'unknown variable'),
            ('unknown_fn','fn main(){launch_program();}', 'undefined function'),
            ('bad_escape',r'fn main(){print("bad\q");}', 'unsupported string escape'),
            ('nan','fn main(){print(1e9999);}', 'invalid number'),
            ('injection','fn main(){print(1);system("rm");}', 'undefined function'),
            # GP05 detects provable type mismatches before C generation.
            ('wrong_value_type','fn main(){let n:int="text";}', 'static type mismatch'),
            ('condition_bool','fn main(){if(1){print("bad");}}', 'static type mismatch'),
            ('bare_condition_bool','fn main(){if 1{print("bad");}}', 'static type mismatch'),
            ('bare_condition_empty','fn main(){if {print("bad");}}', "expects a condition before '{'"),
            ('bare_condition_assign','fn main(){var x=0;if x=1{print("bad");}}', 'assignment is not a'),
            ('bare_condition_nobody','fn main(){if true print("bad");}', "expects a '{' body"),
            ('return_type','fn wrong()->int{return "oops";}fn main(){wrong();}', 'static type mismatch'),
            ('closure_assign_let','fn main(){let a:int=1;let f:fn=fn()->int{a=2;return a;};print(f());}', 'immutable captured let'),
            ('closure_reserved_name','fn main(){let __x:int=1;print(__x);}', 'reserved identifier'),
            # M9 hostile sandbox: undeclared capability = compile error.
            ('cap_read_denied','capabilities env;fn main(){print(try_read_text("a.txt")["ok"]);}', 'capability not declared: file_read'),
            ('cap_write_denied','capabilities file_read;fn main(){print(try_write_text("a.txt","x")["ok"]);}', 'capability not declared: file_write'),
            ('cap_env_denied','capabilities file_read;fn main(){print(env("HOME"));}', 'capability not declared: env'),
            ('cap_process_denied','capabilities env;fn main(){print(try_run(list("hostname"),1000)["ok"]);}', 'capability not declared: process'),
            ('cap_stdin_denied','capabilities env;fn main(){print(read_stdin());}', 'capability not declared: stdin'),
            ('cap_network_denied','capabilities env;fn main(){print(try_tcp_connect("127.0.0.1",80,1000)["ok"]);}', 'capability not declared: network'),
            ('cap_bytes_read_denied','capabilities env;fn main(){print(try_read_bytes("a.bin")["ok"]);}', 'capability not declared: file_read'),
            ('cap_bytes_write_denied','capabilities env;fn main(){print(try_write_bytes("a.bin",list(1))["ok"]);}', 'capability not declared: file_write'),
            ('cap_listen_denied','capabilities env;fn main(){print(try_tcp_listen("127.0.0.1",0)["ok"]);}', 'capability not declared: network'),
            ('cap_accept_denied','capabilities env;fn main(){print(try_tcp_accept(1,1000)["ok"]);}', 'capability not declared: network'),
            ('cap_none','capabilities;fn main(){print(getpid());}', 'capability not declared: process'),
            ('cap_unknown','capabilities teleport;fn main(){print(1);}', 'unknown capability'),
            ('cap_duplicate','capabilities env;capabilities env;fn main(){print(1);}', 'duplicate capabilities'),
            ('cap_bad_root','capabilities file_read "../etc";fn main(){print(1);}', 'capability root'),
            ('cap_abs_root','capabilities file_read "/etc";fn main(){print(1);}', 'capability root'),
            ('cap_mixed_roots','capabilities file_read, file_read "data";fn main(){print(1);}', 'capability'),
            ('gfx_clipboard_arity','capabilities graphics;fn main(){print(try_gfx_clipboard(1,"get"));}', 'builtin arity: try_gfx_clipboard expects 3..3'),
        ]
        for name,src,msg in negative:
            test_compile(src,d,name,expected_fail=msg);tests+=1
        runtime_errors=[
            ('division_by_zero','fn main(){print(10/0);}', 'division by zero'),
            ('out_of_bounds','fn main(){let l=list(1);print(l[5]);}', 'out of bounds'),
            ('assert_fail','fn main(){assert(false,"bad config");}', 'bad config'),
            ('recursion_guard','fn recurse(n:int)->int{if(n<0){return n;}return recurse(n+1);}fn main(){recurse(0);}', 'recursion depth exceeded'),
            ('modulo_type','fn main(){print(5.5 % 2);}', 'modulo needs integers'),
            ('closure_arity','fn main(){let f:fn=fn(x:int)->int{return x;};print(f(1,2));}', 'function arity mismatch'),
            ('closure_not_fn','fn main(){var x:any=42;print(x(1));}', 'expected fn'),
            ('shadow_non_fn_call','fn main(){var keys=[];print(keys({"a":1}));}', 'expected fn'),
            # M13 numeric domain contract: errors, never inf/nan.
            ('log_zero','fn main(){print(log(0));}', 'log of non-positive'),
            ('asin_domain','fn main(){print(asin(2));}', 'asin/acos domain'),
            ('pow_domain','fn main(){print(pow(-2,0.5));}', 'negative base'),
            ('exp_overflow','fn main(){print(exp(1000));}', 'exp overflow'),
            ('trig_too_large','fn main(){print(sin(20000000));}', 'trig argument too large'),
        ]
        for name,src,msg in runtime_errors:
            test_compile(src,d,name,runtime_fail=msg);tests+=1
        # M9: capabilities may only be declared in the root file.
        (d/'capmod.n3').write_text('capabilities env;\nfn helper() -> int { return 1; }\n',encoding='utf8')
        test_compile('import "capmod.n3";fn main(){print(helper());}',d,'cap_in_import',expected_fail='capabilities');tests+=1
        nul=d/'nul.n3';nul.write_bytes(b'fn main(){}\x00fn xyz(){}')
        c=d/'nul.c';p=run([COMPILER,'--general',nul,c]);assert p.returncode and 'embedded NUL' in p.stderr and not c.exists();tests+=1
    print(f'[PASS] General preview GP01: {tests} checks (source -> NOD3 -> C11 -> native runtime; diagnostics and file IO)')
    return 0
if __name__=='__main__':
    try:sys.exit(main())
    except Exception as e:
        print('[FAIL] General regression:',repr(e),file=sys.stderr)
        raise
