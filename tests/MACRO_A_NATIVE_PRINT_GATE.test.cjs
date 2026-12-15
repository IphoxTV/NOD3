"use strict";
/* N3TIR53 PE64 direct collection print parity with both General C11 oracles.
 * Includes empty, multi-segment, record fields, any, function calls and GC.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),
 compiler=path.join(build,"nod3c_unified.exe");
const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1300000});
const expected=[
 "<list:0>","<map:0>","<list:3>","<map:2>","<Capsule>",
 "<list:3>","<map:2>","<list:143>","<map:2>","<list:143>",
 "<map:2>","<list:143>","<map:2>","<map:138>","<list:138>",
 "true","true","<list:143>","<map:138>","<list:138>","list","map",""
].join("\n");
test("N3TIR53 native print(list/map) incl empty/dynamic/multisegment/GC; General C11 parity",()=>{
 assert.ok(vc,"MSVC required to rebuild native compiler and independently compile oracles");
 const oldGP=sha(gp36),oldZip=sha(release);
 fs.mkdirSync(build,{recursive:true});
 const temp=path.join(build,"macro_a_collection_print_gate");fs.mkdirSync(temp,{recursive:true});
 try{
  const src=path.join(temp,"collection_print.n3"),pe=path.join(temp,"native.exe"),
   c1=path.join(temp,"general_ir.c"),c2=path.join(temp,"general_legacy.c"),
   e1=path.join(temp,"general_ir.exe"),e2=path.join(temp,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_collection_print_gc.n3"),src);
  const script=path.join(temp,"bootstrap.cmd");
  fs.writeFileSync(script,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let result=run("cmd.exe",["/d","/c",script],root,29000);
  assert.equal(result.status,0,"bootstrap compiler "+result.stdout+"\n"+result.stderr);
  result=run(compiler,["--ir43-native-tagged",src,pe],temp);
  assert.equal(result.status,0,"native generation "+result.stdout+"\n"+result.stderr);
  const bytes=fs.readFileSync(pe);
  assert.equal(bytes.toString("ascii",0,2),"MZ");
  const off=bytes.readUInt32LE(0x3c);
  assert.equal(bytes.toString("ascii",off,off+4),"PE\0\0");
  assert.equal(bytes.readUInt16LE(off+4),0x8664);
  assert.ok(bytes.length<87000);
  result=run(pe,[],temp);
  assert.equal(result.status,0,"native print runtime "+result.stderr);
  assert.equal(result.stdout.replace(/\r\n/g,"\n"),expected,"native stdout");
  for(const[mode,dest]of [["--general-ir",c1],["--general-legacy",c2]]){
   result=run(compiler,[mode,src,dest],temp);
   assert.equal(result.status,0,mode+" C11 emission "+result.stderr);
  }
  const cl=(source,dest)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dest+'" "'+source+'" /link /Brepro';
  const cs=path.join(temp,"c11.cmd");
  fs.writeFileSync(cs,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   cl(c1,e1),"if errorlevel 1 exit /b 43",cl(c2,e2),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  result=run("cmd.exe",["/d","/c",cs],root,29000);
  assert.equal(result.status,0,"C11 oracle builds "+result.stdout+"\n"+result.stderr);
  for(const exe of [e1,e2]){
   const out=run(exe,[],temp,16000);
   assert.equal(out.status,0,exe+" exited "+out.stderr);
   assert.equal(out.stdout.replace(/\r\n/g,"\n"),expected,exe+" output differs");
  }
  const scriptPE=path.join(temp,"batch.exe");
  result=run("cmd.exe",["/d","/c",path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),src,scriptPE],temp);
  assert.equal(result.status,0,"batch PE emission "+result.stdout+"\n"+result.stderr);
  assert.equal(sha(pe),sha(scriptPE),"CLI and batch PE bytes differ");
  assert.equal(sha(gp36),oldGP,"GP36 compiler changed");
  assert.equal(sha(release),oldZip,"GP36 ZIP changed");
  const receipt={
   status:"PASS",schema:"N3TIR53-native-collection-print-v1",
   native_pe_bytes:bytes.length,native_pe_sha256:sha(pe),
   cases:["empty","single segment","multi-segment","nominal record fields",
    "dynamic any","function parameter","keys(map) temporary list","explicit GC"],
   output:expected,oracles:2,exact_stdout_parity:true,
   linker_free_batch_byte_identical:true,
   compilation_safety:"no GP36 source or binary mutation",
   compiler_sha256:sha(compiler),gp36_sha256:oldGP,gp36_zip_sha256:oldZip,
   source_hashes:{printer:sha(path.join(root,"src","nod3_ir53_collection_print.h")),
    core:sha(path.join(root,"src","nod3_ir43_tagged_core.h")),
    test:sha(__filename)}
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_PRINT_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR53 print(list/map) native PE64, 2 independent C11 oracles, "+
   "GC and multi-segment collections, GP36 frozen");
 }finally{
  fs.rmSync(temp,{recursive:true,force:true,maxRetries:8,retryDelay:150});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
