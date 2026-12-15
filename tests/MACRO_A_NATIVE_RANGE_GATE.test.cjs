"use strict";
/* N3TIR54 direct Windows PE64 range() parity: signed boundaries,
 * 4,097 elements, 33 segments, aliases, records, GC and failure cases.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),
 compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=20000)=>cp.spawnSync(bin,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1250000});
const normalize=s=>s.replace(/\r\n/g,"\n");
const expected=[
 "<list:0>","<list:7>","-3","3","<list:4097>","4097",
 "127","128","4096","-10000000","-9999997",
 "9999997","9999999","true","77","true","true","4096","4097",""
].join("\n");
test("N3TIR54 native range and explicit GC, signed boundaries, General-IR/legacy parity",()=>{
 assert.ok(vc,"MSVC required for compiler bootstrap and independent General C11 oracles");
 const gpHash=sha(gp),zipHash=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_native_range_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  const src=path.join(dir,"range.n3"),pe=path.join(dir,"range.exe"),
   c1=path.join(dir,"general_ir.c"),c2=path.join(dir,"general_legacy.c"),
   e1=path.join(dir,"general_ir.exe"),e2=path.join(dir,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_range_gc.n3"),src);
  const bootstrap=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,29000);
  assert.equal(r.status,0,"NOD3 compiler bootstrap "+r.stdout+"\n"+r.stderr);
  r=run(compiler,["--ir43-native-tagged",src,pe],dir);
  assert.equal(r.status,0,"native range PE64 compilation "+r.stderr);
  const b=fs.readFileSync(pe);
  assert.equal(b.toString("ascii",0,2),"MZ");
  const at=b.readUInt32LE(0x3c);
  assert.equal(b.toString("ascii",at,at+4),"PE\0\0");
  assert.equal(b.readUInt16LE(at+4),0x8664);
  assert.ok(b.length<89000);
  r=run(pe,[],dir,20000);
  assert.equal(r.status,0,"native range process exit "+r.stderr);
  assert.equal(normalize(r.stdout),expected,"native range stdout");
  for(const[mode,dst]of [["--general-ir",c1],["--general-legacy",c2]]){
   const out=run(compiler,[mode,src,dst],dir);
   assert.equal(out.status,0,mode+" General C11 compilation "+out.stderr);
  }
  const cl=(src,dest)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dest+'" "'+src+'" /link /Brepro';
  const cmdb=path.join(dir,"c11.cmd");
  fs.writeFileSync(cmdb,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(c1,e1),
   "if errorlevel 1 exit /b 43",cl(c2,e2),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",cmdb],root,29000);
  assert.equal(r.status,0,"C11 oracle builds "+r.stdout+"\n"+r.stderr);
  for(const exe of [e1,e2]){
   const out=run(exe,[],dir,18000);
   assert.equal(out.status,0,exe+" exit "+out.stderr);
   assert.equal(normalize(out.stdout),expected,exe+" result");
  }
  /* Exercise the exact maximum accepted size in the direct PE64.
   * This is a native stress gate in addition to the smaller three-backend
   * differential example above. No recompilation of the compiler needed. */
  const maxInput=path.join(dir,"max_100000.n3");
  const maxExe=path.join(dir,"max_100000.exe");
  fs.writeFileSync(maxInput,
   'fn main()->int{let a:list=range(-50000,50000);'+
   'print(len(a));print(a[0]);print(a[127]);'+
   'print(a[128]);print(a[99999]);return 0;}\n');
  const maxBuild=run(compiler,["--ir43-native-tagged",maxInput,maxExe],dir);
  assert.equal(maxBuild.status,0,"max-range native build "+maxBuild.stderr);
  const maxExec=run(maxExe,[],dir,20000);
  assert.equal(maxExec.status,0,"max-range 100000 runtime "+maxExec.stderr);
  assert.equal(normalize(maxExec.stdout),"100000\n-50000\n-49873\n-49872\n49999\n",
   "max-range output mismatch");
  const negatives=[
   ["too_long",'fn main()->int{let a:list=range(0,100001);print(len(a));return 0;}'],
   ["reverse",'fn main()->int{print(len(range(5,4)));return 0;}'],
   ["fraction",'fn main()->int{print(len(range(0.25,1)));return 0;}'],
   ["lower_limit",'fn main()->int{print(len(range(-10000001,0)));return 0;}'],
   ["upper_limit",'fn main()->int{print(len(range(0,10000001)));return 0;}'],
   ["dynamic_wrong_type",'fn main()->int{let x:any="0";print(len(range(x,3)));return 0;}']
  ];
  for(const[name,code]of negatives){
   const input=path.join(dir,name+".n3"),exe=path.join(dir,name+".exe");
   fs.writeFileSync(input,code+"\n");
   const compile=run(compiler,["--ir43-native-tagged",input,exe],dir);
   assert.equal(compile.status,0,name+" compile "+compile.stderr);
   const out=run(exe,[],dir,12000);
   assert.equal(out.status,2,name+" must exit 2, got "+out.status);
  }
  assert.equal(sha(gp),gpHash,"GP36 compiler modified");
  assert.equal(sha(zip),zipHash,"GP36 archive modified");
  const receipt={
   status:"PASS",schema:"N3TIR54-native-range-v1",
   native_PE64_bytes:b.length,native_PE64_sha256:sha(pe),
   range_semantics:"integer +/-10 million, exclusive end, <=100k elements",
   full_stdout_parity: true,oracles:2,
   signed_endpoints:true,multi_segment_list_4097:true,
   native_max_range_100000_elements:true,
   nominal_record_gc_survival:true,negatives:negatives.map(([name])=>name),
   output:expected,compiler_sha256:sha(compiler),
   frozen_gp36_sha256:gpHash,frozen_gp36_zip_sha256:zipHash,
   NOD3_1_0:"HOLD",
   source_hashes:{implementation:sha(path.join(root,"src","nod3_ir54_native_range.h")),
    emitter:sha(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    fixture:sha(path.join(root,"examples","general_ir","native_range_gc.n3")),
    gate:sha(__filename)}
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_RANGE_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR54 range PE64: 4097 values, signed General bounds, 6 negative paths, "+
   "GC, 2 independent C11 oracles and immutable GP36");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
