"use strict";
/* N3TIR55: one end-to-end native PE64 feature-convergence fixture.
 * Includes record, range, indexed map, insertion-order keys, collection
 * printing and GC in the same executable, independently verified by two
 * General C11 backends. This gate is not a production PE/security audit.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),
 compiler=path.join(build,"nod3c_unified.exe"),
 gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1200000});
const norm=s=>s.replace(/\r\n/g,"\n");
const expected=[
 "<State>","<list:301>","<map:71>","71","ab","nums",
 "72","self","true","<list:301>","-100","27","200",
 "<map:72>","<list:301>","true","true","<map:72>",
 "<list:72>","State",""
].join("\n");
test("N3TIR55 integrated native tagged PE64: map-index/range/keys/record/print/GC parity",()=>{
 assert.ok(vc,"MSVC required to rebuild compiler and C11 oracles");
 const gpHash=sha(gp),zipHash=sha(release);
 fs.mkdirSync(build,{recursive:true});
 const tmp=path.join(build,"macro_a_native_integrated_gate");fs.mkdirSync(tmp,{recursive:true});
 try{
  const input=path.join(tmp,"all.n3"),pe=path.join(tmp,"all.exe"),
   c1=path.join(tmp,"ir.c"),c2=path.join(tmp,"legacy.c"),
   e1=path.join(tmp,"ir.exe"),e2=path.join(tmp,"legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_tagged_integrated.n3"),input);
  const buildCompiler=path.join(tmp,"bootstrap.cmd");
  fs.writeFileSync(buildCompiler,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",buildCompiler],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const json=run(compiler,["--ir36-ir",input],tmp);
  assert.equal(json.status,0,"canonical IR export "+json.stderr);
  const tree=JSON.parse(json.stdout);
  assert.ok((tree.opt_in_targets||[]).includes("pe64-tagged"));
  assert.equal(tree.runtime_profiles.pe64_tagged.map_enumeration,
   "insertion-order-managed-list");
  assert.equal(tree.runtime_profiles.pe64_tagged.map_index,
   "djb2-32-bucket256-linked-collisions");
  r=run(compiler,["--ir43-native-tagged",input,pe],tmp);
  assert.equal(r.status,0,"native tagged PE64 emission "+r.stderr);
  const batch=path.join(tmp,"by_batch.exe");
  r=run("cmd.exe",["/d","/c",
   path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),input,batch],tmp);
  assert.equal(r.status,0,"batch direct PE64 emission "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(batch),sha(pe),"CLI and batch executables differ");
  const defaultPE=path.join(build,"nod3_tagged_integrated_demo.exe");
  r=run("cmd.exe",["/d","/c",
   path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat")],root,14000);
  assert.equal(r.status,0,"default batch without args "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(defaultPE),sha(pe),
   "default batch binary differs from direct CLI binary");
  const defaultRun=run(defaultPE,[],root,15000);
  assert.equal(defaultRun.status,0,"default demo exe exit "+defaultRun.stderr);
  assert.equal(norm(defaultRun.stdout),expected,
   "default integrated demo does not execute as documented");
  const bytes=fs.readFileSync(pe);
  assert.equal(bytes.toString("ascii",0,2),"MZ");
  const off=bytes.readUInt32LE(0x3c);
  assert.equal(bytes.toString("ascii",off,off+4),"PE\0\0");
  assert.equal(bytes.readUInt16LE(off+4),0x8664);
  const native=run(pe,[],tmp,16000);
  assert.equal(native.status,0,"native process exit "+native.stderr);
  assert.equal(norm(native.stdout),expected,"integrated native output mismatch");
  for(const[mode,file]of [["--general-ir",c1],["--general-legacy",c2]]){
   r=run(compiler,[mode,input,file],tmp);
   assert.equal(r.status,0,mode+" C11 emit "+r.stderr);
  }
  const cl=(src,dst)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dst+'" "'+src+'" /link /Brepro';
  const oracles=path.join(tmp,"oracles.cmd");
  fs.writeFileSync(oracles,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(c1,e1),
   "if errorlevel 1 exit /b 43",cl(c2,e2),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",oracles],root,29000);
  assert.equal(r.status,0,"C11 oracle builds "+r.stdout+"\n"+r.stderr);
  for(const exe of [e1,e2]){
   const out=run(exe,[],tmp,16000);
   assert.equal(out.status,0,exe+" exit "+out.stderr);
   assert.equal(norm(out.stdout),expected,exe+" output mismatch");
  }
  assert.equal(sha(gp),gpHash,"frozen GP36 compiler changed");
  assert.equal(sha(release),zipHash,"frozen GP36 ZIP changed");
  const receipt={
   status:"PASS",schema:"N3TIR55-integrated-native-feature-gate-v1",
   executable_bytes:bytes.length,PE64_sha256:sha(pe),
   native_emitted_without_external_C_linker:true,
   batch_PE_byte_identical:true,default_batch_emitted_and_executed:true,
   General_C11_oracles:2,
   stdout_identical:true,stdout:expected,
   features:["nominal record","growable indexed maps","ordered keys(map)",
     "growable list","range","print list/map","any","transitive GC","cycles"],
   GP36_frozen_sha256:gpHash,GP36_zip_sha256:zipHash,
   compiler_sha256:sha(compiler),
   source_hashes:{fixture:sha(path.join(root,"examples","general_ir","native_tagged_integrated.n3")),
    emitter:sha(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    gate:sha(__filename)},release_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_INTEGRATED_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR55 integrated PE64: indexed map/keys/range/print/records/GC; "+
   "two General C11 oracles, byte-identical batch, frozen GP36");
 }finally{
  fs.rmSync(tmp,{recursive:true,force:true,maxRetries:8,retryDelay:160});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
