"use strict";
/* N3TIR44: native mark/sweep GC for process-heap strings.
 * Differential test on actual Windows x64 native executable and both
 * General C11 backends. Root safety across user calls + material reclaimed.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const oldCompiler=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const oldZip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=t=>t.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1800000
});
const expected=[
 "K-live","abcd","true","true","true","K-live","abcd","true","180",""
].join("\n");
test("N3TIR44 native GC: traced heap strings, retained roots, released allocations, C11 parity",()=>{
 assert.ok(vc,"MSVC needed to recompile NOD3 and the independent General oracles");
 const gpHash=hash(oldCompiler),zipHash=hash(oldZip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_native_gc_gate");
 fs.mkdirSync(work,{recursive:true});
 const input=path.join(work,"native_gc.n3");
 const pe=path.join(work,"native_gc.exe");
 const strictC=path.join(work,"strict_general.c");
 const legacyC=path.join(work,"historical_general.c");
 const strictExe=path.join(work,"strict_general.exe");
 const legacyExe=path.join(work,"historical_general.exe");
 try{
  fs.copyFileSync(path.join(root,"examples","general_ir","native_tagged_gc.n3"),input);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,30000);
  assert.equal(r.status,0,"NOD3 bootstrap "+r.stdout+"\n"+r.stderr);
  const exported=run(compiler,["--ir36-ir",input],work);
  assert.equal(exported.status,0,"IR JSON "+exported.stderr);
  const canonical=JSON.parse(exported.stdout);
  assert.ok((canonical.opt_in_targets||[]).includes("pe64-tagged"));
  assert.equal(canonical.runtime_profiles.pe64_tagged.native_codegen,true);
  assert.equal(canonical.runtime_profiles.pe64_tagged.automatic_gc,false);
  r=run(compiler,["--ir43-native-tagged",input,pe],work);
  assert.equal(r.status,0,"tagged PE64 GC emit "+r.stdout+"\n"+r.stderr);
  const fromBatch=path.join(work,"tagged_by_batch.exe");
  r=run("cmd.exe",["/d","/c",path.join(root,
    "tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),input,fromBatch],work,18000);
  assert.equal(r.status,0,"linker-free tagged batch "+r.stdout+"\n"+r.stderr);
  assert.equal(hash(fromBatch),hash(pe),"batch/CLI tagged PE differs");
  assert.ok(fs.statSync(pe).size<40000,"native tagged GC code image exceeded expected size");
  const bytes=fs.readFileSync(pe);
  assert.equal(bytes.toString("ascii",0,2),"MZ");
  const peAt=bytes.readUInt32LE(0x3c);
  assert.equal(bytes.toString("ascii",peAt,peAt+4),"PE\0\0");
  assert.equal(bytes.readUInt16LE(peAt+4),0x8664);
  assert.ok(bytes.includes(Buffer.from("HeapFree\0","ascii")),
    "native GC PE must import HeapFree from kernel32");
  const native=run(pe,[],work,18000);
  assert.equal(native.status,0,"native GC execution "+native.stderr);
  assert.equal(norm(native.stdout),expected,"native GC output");

  for(const [mode,file] of [["--general-ir",strictC],
                             ["--general-legacy",legacyC]]){
   r=run(compiler,[mode,input,file],work);
   assert.equal(r.status,0,mode+" C11 compilation "+r.stderr);
  }
  const batch=path.join(work,"build_oracles.cmd");
  const cl=(input,output)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+output+'" "'+input+'" /link /Brepro';
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",cl(strictC,strictExe),
    "if errorlevel 1 exit /b 42",cl(legacyC,legacyExe),
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,32000);
  assert.equal(r.status,0,"C11 oracle targets "+r.stdout+"\n"+r.stderr);
  for(const pathExe of [strictExe,legacyExe]){
   const out=run(pathExe,[],work,18000);
   assert.equal(out.status,0,pathExe+" exit "+out.stderr);
   assert.equal(norm(out.stdout),expected,pathExe+" GC parity");
  }
  const noAlloc=path.join(work,"gc_empty.n3"),noAllocPE=path.join(work,"gc_empty.exe");
  fs.writeFileSync(noAlloc,"fn main()->int { print(gc()); return 0; }\n");
  r=run(compiler,["--ir43-native-tagged",noAlloc,noAllocPE],work);
  assert.equal(r.status,0,"empty GC compile "+r.stderr);
  const empty=run(noAllocPE,[],work);
  assert.equal(empty.status,0,"empty GC execution "+empty.stderr);
  assert.equal(norm(empty.stdout),"0\n","empty heap gc() must free zero bytes");

  assert.equal(hash(oldCompiler),gpHash,"frozen GP36 changed");
  assert.equal(hash(oldZip),zipHash,"frozen GP36 ZIP changed");
  const receipt={
   status:"PASS",schema:"N3TIR44-native-string-GC-v1",
   gc_kind:"explicit conservative tagged-root mark/sweep",
   imported_HeapFree:true,heap_budget_bytes:67108864,
   linker_free_batch_matches_cli:true,export_declares_pe64_tagged:true,
   heap_layout:"next/charged_size/length/payload",
   string_roots:"active Windows stack words with exact NaN-boxed string pointers",
   roots_survive_nested_callee_gc:true,
   unreachable_strings_reclaimed:true,memory_used_drops_after_gc:true,
   gc_empty_heap_returns_zero:true,
   programs_compiled_native:2,programs_executed_native:2,
   general_backends_compiled:2,general_backends_executed:2,
   parity:true,stdout:expected,
   native_pe_bytes:bytes.length,native_pe_sha256:hash(pe),
   compiler_sha256:hash(compiler),
   frozen_gp36_sha256:gpHash,frozen_gp36_zip_sha256:zipHash,
   gc_limitations:["conservative roots can retain dead strings",
     "no recursive objects","no automatic GC","no lists/maps/records"],
   native_full_General:false,NOD3_1_0:"HOLD",
   source_hashes:{
    heap_gc:hash(path.join(root,"src","nod3_ir44_gc.h")),
    tagged_emitter:hash(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    writer:hash(path.join(root,"src","nod3_native_pe64_gp29.c")),
    test:hash(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_GC_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] native PE64 mark/sweep: freed garbage and preserved live strings; "+
    "General IR+legacy parity; GP36 frozen");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
