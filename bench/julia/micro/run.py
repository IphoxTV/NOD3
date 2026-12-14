import subprocess,time,statistics,os,pathlib,json
d=pathlib.Path(__file__).parent; root=d.parents[2]
subprocess.run(["python3","tools/nod3.py","build","bench/julia/micro/micro.n3","-o","/tmp/micro_nod3"],cwd=root,check=True)
subprocess.run(["gcc","-O2","-o","/tmp/micro_c",str(d/"micro.c"),"-lm"],check=True)
env=dict(os.environ,NOD3_THREADS="1")
# Blocco B: annotated vs unannotated (inferred) vs C, interleaved
# rounds with rotating order so load drift hits every variant.
# Outputs must be identical inside a group (matmul excluded: the
# NOD3 ml_pattern and the C pattern are different matrices).
GROUPS={
 "fib":([("nod3_unann","fib"),("nod3_ann","fib_ann"),("c","fib")],9),
 "pisum":([("nod3_ann","pisum"),("nod3_unann","pisum_unann"),("c","pisum")],9),
 "loop":([("nod3_unann","loop"),("nod3_ann","loop_ann"),("c","loop")],9),
 "matmul":([("nod3","matmul"),("c","matmul")],5),
}
out={"loadavg_start":os.getloadavg()}
for group,(variants,rounds) in GROUPS.items():
  times={name:[] for name,_ in variants}; outs={}
  for r in range(rounds):
    order=variants[r%len(variants):]+variants[:r%len(variants)]
    for name,task in order:
      exe="/tmp/micro_c" if name=="c" else "/tmp/micro_nod3"
      t=time.perf_counter()
      p=subprocess.run([exe,task],capture_output=True,text=True,env=env)
      times[name].append((time.perf_counter()-t)*1000)
      assert p.returncode==0,(group,name,p.stderr)
      outs[name]=p.stdout.strip()
  if group!="matmul":
    assert len(set(outs.values()))==1,(group,outs)
  res={}
  for name,_ in variants:
    res[name]={"min_ms":min(times[name]),
               "median_ms":statistics.median(times[name]),
               "out":outs[name]}
  if "c" in res:
    for name,_ in variants:
      if name!="c":
        res[name+"_over_c_min"]=res[name]["min_ms"]/res["c"]["min_ms"]
  out[group]=res;print(group,res)
out["loadavg_end"]=os.getloadavg()
(d/"results.json").write_text(json.dumps(out,indent=1))
print("loadavg",out["loadavg_start"],"->",out["loadavg_end"])
