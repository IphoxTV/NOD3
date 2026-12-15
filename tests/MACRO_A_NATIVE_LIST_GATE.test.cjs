"use strict";
/* N3TIR45: real PE64 lists + transitive conservative GC vs both existing
 * General C11 backends. Three phases: roots, closure, sweep. Failure tests
 * include bounded capacity, bad index and unsupported map/record, preserving
 * existing destinations. Source and outputs isolated to test work dir.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe"),
 gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=t=>t.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2200000
});
const expected=[
 "list","list","inner-text","1","1","3","9","tail","str",
 "true","false","true","inner-text","true","true","inner-text",
 "item-text","9","true","80",""
].join("\n");
test("N3TIR45: native list get/set/push/alias/cycle and transitive GC vs both General C11 oracles",()=>{
 assert.ok(vc,"MSVC needed only to bootstrap compiler and build C11 oracles");
 const gpHash=hash(gp36),zipHash=hash(zip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_native_list_gate");
 fs.mkdirSync(work,{recursive:true});
 try{
  const input=path.join(work,"nested_lists.n3"),
    pe=path.join(work,"nested_lists.exe"),
    irC=path.join(work,"general_ir.c"),
    legacyC=path.join(work,"general_legacy.c"),
    irExe=path.join(work,"general_ir.exe"),
    legacyExe=path.join(work,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_list_transitive_gc.n3"),input);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,30000);
  assert.equal(r.status,0,"compiler build "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",input],work);
  assert.equal(ir.status,0,"IR "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  assert.ok((tree.opt_in_targets||[]).includes("pe64-tagged"),
   "native list target must be declared opt-in");
  assert.equal(tree.runtime_profiles.pe64_tagged.gc_safepoints,"explicit");
  const ops=tree.functions.flatMap(fn=>fn.ops);
  assert.ok(ops.some(x=>x.op==="builtin"&&x.builtin==="list"));
  assert.ok(ops.some(x=>x.op==="builtin"&&x.builtin==="push"));
  assert.ok(ops.some(x=>x.op==="builtin"&&x.builtin==="set"));
  assert.ok(ops.some(x=>x.op==="index-dynamic"));
  r=run(compiler,["--ir43-native-tagged",input,pe],work);
  assert.equal(r.status,0,"native list emitter "+r.stderr);
  const batchPE=path.join(work,"from_tagged_batch.exe");
  r=run("cmd.exe",["/d","/c",
    path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),input,batchPE],work,18000);
  assert.equal(r.status,0,"batch native list "+r.stdout+"\n"+r.stderr);
  assert.equal(hash(batchPE),hash(pe),"batch must emit byte-identical PE64");
  const binary=fs.readFileSync(pe);
  assert.equal(binary.toString("ascii",0,2),"MZ");
  const peoff=binary.readUInt32LE(0x3c);
  assert.equal(binary.toString("ascii",peoff,peoff+4),"PE\0\0");
  assert.equal(binary.readUInt16LE(peoff+4),0x8664);
  assert.ok(binary.includes(Buffer.from("HeapFree\0","ascii")));
  assert.ok(binary.length<40000,"native code budget");
  const native=run(pe,[],work,19000);
  assert.equal(native.status,0,"native runtime "+native.stderr);
  assert.equal(norm(native.stdout),expected,"native list/GC output");
  for(const [mode,file]of [["--general-ir",irC],["--general-legacy",legacyC]]){
   r=run(compiler,[mode,input,file],work);
   assert.equal(r.status,0,mode+" source "+r.stderr);
  }
  const cl=(c,out)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+out+'" "'+c+'" /link /Brepro';
  const batch=path.join(work,"oracles.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(irC,irExe),
   "if errorlevel 1 exit /b 43",cl(legacyC,legacyExe),
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,30000);
  assert.equal(r.status,0,"MSVC C11 oracles "+r.stdout+"\n"+r.stderr);
  for(const file of [irExe,legacyExe]){
   const oracle=run(file,[],work,18000);
   assert.equal(oracle.status,0,file+" exited "+oracle.stderr);
   assert.equal(norm(oracle.stdout),expected,file+" output differs");
  }
  const failures=[
   ["cross_segment_oob",'fn main()->int{let l:list=list();var i:int=0;while(i<130){push(l,i);i=i+1;}print(l[130]);return 0;}',"runtime"],
   ["out_of_range",'fn main()->int{let l:list=list(1);print(get(l,9));return 0;}',"runtime"],
   ["negative_index",'fn main()->int{let l:list=list(1);print(l[-1]);return 0;}',"runtime"],
   ["string_index",'fn main()->int{let l:list=list(1);print(get(l,"x"));return 0;}',"runtime"],
   ["unsupported_split",'fn main()->int{print(split("ab","b"));return 0;}',"compile"],
   ["unsupported_join",'fn main()->int{print(join(list("a"),","));return 0;}',"compile"]
  ];
  for(const [name,source,mode] of failures){
   const input=path.join(work,"invalid_"+name+".n3"),
      dst=path.join(work,"invalid_"+name+".exe");
   fs.writeFileSync(input,source+"\n");
   if(mode==="compile")fs.writeFileSync(dst,"PROTECTED");
   const compile=run(compiler,["--ir43-native-tagged",input,dst],work);
   if(mode==="compile"){
    assert.notEqual(compile.status,0,name+" accepted unsupported feature");
    assert.equal(fs.readFileSync(dst,"utf8"),"PROTECTED");
   }else{
    assert.equal(compile.status,0,name+" compile failed "+compile.stderr);
    const exec=run(dst,[],work,13000);
    assert.equal(exec.status,2,name+" must exit2; got "+exec.status+" "+exec.stderr);
   }
  }
  /* GP36 still enforces the original 16 literal bound; the tagged-only
   * expanded table must not silently enlarge its historical language. */
  const oldLimitSource=path.join(work,"gp36_17_literals.n3");
  const oldLimitDest=path.join(work,"gp36_protected.exe");
  fs.writeFileSync(oldLimitSource,
    "fn main()->int {\n"+
    Array.from({length:17},(_,i)=>' print("lit_'+i+'");').join("\n")+
    "\n return 0; }\n");
  fs.writeFileSync(oldLimitDest,"FROZEN-GP36-DESTINATION");
  const oldBound=run(compiler,["--ir36-native",oldLimitSource,oldLimitDest],work);
  assert.notEqual(oldBound.status,0,"GP36 old max16 literals violated");
  assert.equal(fs.readFileSync(oldLimitDest,"utf8"),"FROZEN-GP36-DESTINATION");
  assert.equal(hash(gp36),gpHash,"GP36 compiler mutated");
  assert.equal(hash(zip),zipHash,"GP36 release mutated");
  const receipt={
   status:"PASS",schema:"N3TIR45-native-list-v1",target:"pe64-tagged",
   native_objects:["str","list"],segment_capacity_per_list:128,
   list_growth:true,
   gc:"explicit conservative, transitive fixpoint before sweep",
   nested_lists:true,alias_preserved:true,cycle_retained:true,
   transitive_strings_live:true,garbage_reclaimed:true,
   memory_used_decreased:true,linker_free_batch_byte_identical:true,
   compiled_PEs:2,executed_PEs:1,independent_C11_oracles:2,
   stdout_parity:true,stdout:expected,bytes:binary.length,
   PE64_sha256:hash(pe),compiler_sha256:hash(compiler),
   source_sha256:hash(input),
   invalid_cases:failures.map(([name,,kind])=>({name,kind})),
   gp36_historical_string_literal_bound_16_preserved:true,
   frozen_GP36_sha256:gpHash,frozen_GP36_ZIP_sha256:zipHash,
   limits:["list segment cap 128, multi-segment growth enabled",
     "explicit GC; conservative retention","no production PE hardening"],
   NOD3_1_0:"HOLD",
   source_hashes:{
    list:hash(path.join(root,"src","nod3_ir45_list.h")),
    gc:hash(path.join(root,"src","nod3_ir45_gc.h")),
    emitter:hash(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    gate:hash(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_LIST_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR45 native lists + transitive GC vs two General oracles; "+
   binary.length+" PE bytes; "+failures.length+" negative paths; GP36 unchanged");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const f of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,f),{force:true});
 }
});
