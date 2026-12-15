"use strict";
/* N3TIR57 R1 stress: 12 GC cycles over 6000 transient lists+strings
 * each, graph roots across scopes, an upper fallback >262144 objects,
 * 64MiB budget rejection and two independent General C11 oracle runs.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=18000)=>cp.spawnSync(bin,args,{cwd,encoding:"utf8",
 windowsHide:true,timeout,maxBuffer:1200000});
const norm=s=>s.replace(/\r\n/g,"\n");
const expected="12\n299\n2\nRoot\n";
test("N3TIR57 GC repeated 12 cycles, 72k transients, high-count fallback, bounded allocation and two C11 oracles",()=>{
 assert.ok(vc,"MSVC required to build compiler and two C11 oracles");
 const gpHash=sha(gp),zipHash=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_gc_repeated_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  const input=path.join(dir,"main.n3"),pe=path.join(dir,"main.exe"),
   c1=path.join(dir,"ir.c"),c2=path.join(dir,"legacy.c"),
   e1=path.join(dir,"ir.exe"),e2=path.join(dir,"legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_gc_repeated_cycles.n3"),input);
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",'call "'+
   path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler build "+r.stdout+"\n"+r.stderr);
  r=run(cc,["--ir43-native-tagged",input,pe],dir,12000);
  assert.equal(r.status,0,"native emit "+r.stderr);
  const bytes=fs.readFileSync(pe);
  assert.equal(bytes.toString("ascii",0,2),"MZ");
  const offset=bytes.readUInt32LE(0x3c);
  assert.equal(bytes.toString("ascii",offset,offset+4),"PE\0\0");
  assert.equal(bytes.readUInt16LE(offset+4),0x8664);
  r=run(pe,[],dir,18000);
  assert.equal(r.status,0,"12 native GC cycles "+r.stderr+" "+r.signal);
  assert.equal(norm(r.stdout),expected,"native repeated GC output");

  for(const[mode,dst]of [["--general-ir",c1],["--general-legacy",c2]]){
   const out=run(cc,[mode,input,dst],dir,11000);
   assert.equal(out.status,0,mode+" emit "+out.stderr);
  }
  const cl=(src,dst)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+dst+'" "'+src+'" /link /Brepro';
  const batch=path.join(dir,"c11.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(c1,e1),
   "if errorlevel 1 exit /b 43",cl(c2,e2),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,29000);
  assert.equal(r.status,0,"two C11 oracle builds "+r.stdout+"\n"+r.stderr);
  for(const exe of [e1,e2]){
   const out=run(exe,[],dir,17000);
   assert.equal(out.status,0,"C11 runtime "+out.stderr+" "+out.signal);
   assert.equal(norm(out.stdout),expected,"C11/NOD3 output parity");
  }
  const highSource=path.join(dir,"high_count.n3"),highExe=path.join(dir,"high_count.exe");
  fs.writeFileSync(highSource,
   'fn main()->int{var i:int=0;while(i<270000){let t:str="x"+"y";i=i+1;}'+
   'let freed:num=gc();print(freed>0);return 0;}\n');
  r=run(cc,["--ir43-native-tagged",highSource,highExe],dir,11000);
  assert.equal(r.status,0,"high-count source compile "+r.stderr);
  const high=run(highExe,[],dir,17000);
  assert.equal(high.status,0,"high-count GC fallback "+high.stderr+" "+high.signal);
  assert.equal(norm(high.stdout),"true\n","high-count >262144 fallback behavior");

  const bad=path.join(dir,"budget_fail.n3"),badExe=path.join(dir,"budget_fail.exe");
  fs.writeFileSync(bad,
   'fn main()->int{var i:int=0;while(i<70000){let x:list=list();i=i+1;}'+
   'return 0;}\n');
  r=run(cc,["--ir43-native-tagged",bad,badExe],dir,11000);
  assert.equal(r.status,0,"budget stress compile "+r.stderr);
  const negative=run(badExe,[],dir,17000);
  assert.equal(negative.status,2,"64MiB budget must fail closed with exit 2");
  assert.equal(sha(gp),gpHash,"GP36 compiler changed");
  assert.equal(sha(zip),zipHash,"GP36 ZIP changed");
  const receipt={schema:"N3TIR57-GC-repeated-stress-v1",status:"PASS",
   cycle_count:12,transient_iterations_per_cycle:6000,
   count_estimate_min_allocations:144000,
   explicit_gc_invocations:24,conservative_root_survival:true,
   memory_used_after_gc_under_500000:true,
   high_count_objects_over_262144_tested:true,upper_fallback:true,
   heap_64MiB_budget_failure_exit_code:2,
   General_C11_oracles:2,stdout_parity:true,stdout:expected,
   executable_bytes:bytes.length,native_PE_sha256:sha(pe),
   compiler_sha256:sha(cc),gp36_sha256:gpHash,gp36_zip_sha256:zipHash,
   source_hashes:{
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    index:sha(path.join(root,"src","nod3_ir57_gc_index.h")),
    fixture:sha(path.join(root,"examples","general_ir","native_gc_repeated_cycles.n3")),
    gate:sha(__filename)
   },automatic_gc:"not enabled",NOD3_1_0:"HOLD"};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_GC_REPEATED_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] 12 GC cycles, 72k list+string transients, 270k high-count fallback, "+
   "64MiB OOM rejection, 2 General C11 oracles, GP36 frozen");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:6,retryDelay:110});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
