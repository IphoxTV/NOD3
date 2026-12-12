#!/usr/bin/env python3
"""Measured local proofs for docs/TESI.md. Linux only; no network."""
import json, os, pathlib, shutil, statistics, subprocess, sys, tempfile, time
ROOT = pathlib.Path(__file__).resolve().parents[2]
TESI = ROOT / "bench/tesi"

def run(cmd, cwd=ROOT, timeout=60):
    t=time.perf_counter(); p=subprocess.run(cmd,cwd=cwd,text=True,capture_output=True,timeout=timeout)
    return {"cmd":cmd,"exit":p.returncode,"stdout":p.stdout.strip(),"stderr":p.stderr.strip()[-500:],
            "seconds":round(time.perf_counter()-t,6)}
def median(cmd,n=5,cwd=ROOT):
    vals=[]; last=None
    for _ in range(n):
        last=run(cmd,cwd=cwd); vals.append(last["seconds"])
    return {"median_s":round(statistics.median(vals),6),"runs_s":vals,"exit":last["exit"],"stdout":last["stdout"]}
def build(name):
    p=run([sys.executable,"tools/nod3.py","build",f"bench/tesi/{name}.n3"],timeout=120)
    exe=ROOT/"build_general"/name
    return {"build":p,"exe_bytes":exe.stat().st_size if exe.exists() else None,"exe":str(exe)}

def main():
    out={"environment":{x:shutil.which(x) for x in
        "python3 node go rustc java javac dotnet gcc g++ lua php ruby swiftc kotlinc sqlite3 bash".split()},
        "spec_bytes":(ROOT/"LLM_SPEC.md").stat().st_size,
        "spec_tokens_est_bytes_div_4":round((ROOT/"LLM_SPEC.md").stat().st_size/4)}
    (TESI/"tesi.db").unlink(missing_ok=True)
    builds={}
    for name in ["hello","loop","data","tasks","db","ui_exact","native","glue","traversal"]:
        builds[name]=build(name)
    out["nod3_builds"]={k:{"exe_bytes":v["exe_bytes"],"build_exit":v["build"]["exit"]} for k,v in builds.items()}
    out["nod3"]={
      "hello_startup":median([builds["hello"]["exe"]],9),
      "loop_10m":median([builds["loop"]["exe"],"10000000"],5),
      "data_schema_csv_stats":median([builds["data"]["exe"]],5),
      "tasks_1000x10":median([builds["tasks"]["exe"]],3),
      "db_injection":run([builds["db"]["exe"]]),
      "ui_exact":run([builds["ui_exact"]["exe"]]),
      "native_ffi":run([builds["native"]["exe"]]),
      "glue_no_shell":run([builds["glue"]["exe"]]),
      "traversal":run([builds["traversal"]["exe"]]),
      "hostile_check":run([sys.executable,"tools/nod3.py","check","bench/tesi/hostile.n3"]),
      "check_data_direct_nod3c":median(["build_general/nod3c","--check","bench/tesi/data.n3"],9),
    }
    with tempfile.TemporaryDirectory() as td:
        td=pathlib.Path(td)
        (td/"loop.py").write_text("import sys\ns=0\nfor i in range(1,int(sys.argv[1])+1): s+=i\nprint(s)\n")
        (td/"loop.js").write_text("let s=0;const n=Number(process.argv[2]);for(let i=1;i<=n;i++)s+=i;console.log(s)\n")
        # Runtime N for every loop: a literal bound lets GCC fold the C loop
        # to a closed form (~1 ms), which is not a loop measurement.
        (td/"loop.c").write_text('#include <stdio.h>\n#include <stdlib.h>\nint main(int argc,char**argv){long long n=atoll(argv[1]);long long s=0;for(long long i=1;i<=n;i++)s+=i;printf("%lld\\n",s);}\n')
        (td/"hello.py").write_text('print("hello")\n'); (td/"hello.js").write_text('console.log("hello")\n')
        (td/"tasks.py").write_text("import asyncio\nasync def w():\n for _ in range(10): await asyncio.sleep(0)\nasync def m(): await asyncio.gather(*[w() for _ in range(1000)])\nasyncio.run(m());print('tasks 1000')\n")
        (td/"data.py").write_text("import csv,json,statistics,io\nrows=list(csv.DictReader(io.StringIO('name,score\\nAstra,90\\nBo,70\\n')))\nprint('rows',len(rows),'median',statistics.median([90,70,100]))\n")
        subprocess.run(["gcc","-O2","-std=c11",str(td/"loop.c"),"-o",str(td/"loop_c")],check=True)
        out["comparators"]={
          "python_hello":median([sys.executable,str(td/"hello.py")],9),
          "node_hello":median(["node",str(td/"hello.js")],9),
          "python_loop_10m":median([sys.executable,str(td/"loop.py"),"10000000"],3),
          "node_loop_10m":median(["node",str(td/"loop.js"),"10000000"],5),
          "c_loop_10m":median([str(td/"loop_c"),"10000000"],5),
          "c_exe_bytes":(td/"loop_c").stat().st_size,
          "python_data":median([sys.executable,str(td/"data.py")],5),
          "python_asyncio_1000x10":median([sys.executable,str(td/"tasks.py")],3),
          "bash_glue":run(["bash","-c","printf 'a b c\\n' | wc -w"]),
          "sqlite_injection_bound":run(["sqlite3",":memory:",
            "create table users(name,score); insert into users values('x''; DROP TABLE users; --',90),('Astra',70); select count(*) from users where name='x''; DROP TABLE users; --'; select count(*) from users;"]),
          "node_json":run(["node","-e","console.log(JSON.stringify(JSON.parse('{\\\"hp\\\":90}')))"]),
          "python_decimal":run([sys.executable,"-c","from decimal import Decimal;print(Decimal('0.1')+Decimal('0.2'))"]),
        }
    out["source_bytes"]={p.name:p.stat().st_size for p in sorted(TESI.glob("*.n3"))}
    (TESI/"results.json").write_text(json.dumps(out,indent=2)+"\n")
    print(json.dumps(out,indent=2))
if __name__=="__main__": main()
