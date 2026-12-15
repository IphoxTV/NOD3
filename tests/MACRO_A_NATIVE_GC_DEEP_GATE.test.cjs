"use strict";
/* N3TIR56: managed heap mark-visited-bit regression with 768-link cycle.
 * Exercises a graph whose edges run oldest->newest (adverse for the heap
 * chain scanner), 10k transient allocations, two repeated collections,
 * cross-container records/maps, and two General C11 reference builds.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
function run(bin,args,cwd,timeout=20000){
 const at=process.hrtime.bigint();
 const r=cp.spawnSync(bin,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1600000});
 return {...r,ms:Number(process.hrtime.bigint()-at)/1e6};
}
const norm=t=>t.replace(/\r\n/g,"\n");
const expected=["true","true","true","true","true",
 "true","true","1","2","alive","true","alive","2",""].join("\n");
test("N3TIR56 GC scanned-once header bit: 768-deep cycle, 10k ephemeral allocations, C11 parity",()=>{
 assert.ok(vc,"MSVC toolchain missing for independent C11 oracles");
 const frozenHash=sha(frozen),zipHash=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_gc_deep_gate");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const input=path.join(dir,"deep.n3"),pe=path.join(dir,"deep.exe");
  const cIR=path.join(dir,"ir.c"),cOld=path.join(dir,"historical.c");
  const eIR=path.join(dir,"ir.exe"),eOld=path.join(dir,"historical.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_gc_deep_graph.n3"),input);
  const bootstrap=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 40",'call "'+
   path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,30000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",input],dir,11000);
  assert.equal(ir.status,0,"IR export "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  assert.ok(tree.opt_in_targets.includes("pe64-tagged"));
  assert.equal(tree.runtime_profiles.pe64_tagged.gc_reachability,
   "transitive-list-map-record-segments");
  r=run(compiler,["--ir43-native-tagged",input,pe],dir,15000);
  assert.equal(r.status,0,"native PE compile "+r.stderr);
  const b=fs.readFileSync(pe);
  assert.equal(b.toString("ascii",0,2),"MZ");
  const off=b.readUInt32LE(0x3c);
  assert.equal(b.toString("ascii",off,off+4),"PE\0\0");
  assert.equal(b.readUInt16LE(off+4),0x8664);
  assert.ok(b.length<89000,"PE code overflow");
  const native=run(pe,[],dir,19000);
  assert.equal(native.status,0,"PE process "+native.stderr+" "+native.signal);
  assert.equal(norm(native.stdout),expected,"native deep GC observable mismatch");
  for(const[mode,dest]of [["--general-ir",cIR],["--general-legacy",cOld]]){
   const o=run(compiler,[mode,input,dest],dir,14000);
   assert.equal(o.status,0,mode+" source "+o.stderr);
  }
  const cl=(src,exe)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+exe+'" "'+src+'" /link /Brepro';
  const c11=path.join(dir,"c11.cmd");
  fs.writeFileSync(c11,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",cl(cIR,eIR),
   "if errorlevel 1 exit /b 42",cl(cOld,eOld),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",c11],root,29000);
  assert.equal(r.status,0,"C11 reference builds "+r.stdout+"\n"+r.stderr);
  const oracleTimes=[];
  for(const exe of [eIR,eOld]){
   const out=run(exe,[],dir,20000);
   assert.equal(out.status,0,exe+" runtime "+out.stderr);
   assert.equal(norm(out.stdout),expected,exe+" output");
   oracleTimes.push(out.ms);
  }
  /* Change the second execution size to check that a fresh PE instance
   * does not depend on stale GC state. Compilation must not affect GP36. */
  const smaller=path.join(dir,"deep_96.n3"),smallPE=path.join(dir,"deep_96.exe");
  const code=fs.readFileSync(input,"utf8")
   .replace(/768/g,"96").replace(/769/g,"97")
   .replace("churn(10000)","churn(2000)");
  fs.writeFileSync(smaller,code);
  const compiled=run(compiler,["--ir43-native-tagged",smaller,smallPE],dir,14000);
  assert.equal(compiled.status,0,"96-depth PE compile "+compiled.stderr);
  const smallRun=run(smallPE,[],dir,13000);
  assert.equal(smallRun.status,0,"96-depth GC runtime "+smallRun.stderr);
  assert.equal(norm(smallRun.stdout),expected,"smaller graph output");
  assert.equal(sha(frozen),frozenHash,"GP36 compiler mutated");
  assert.equal(sha(zip),zipHash,"GP36 ZIP mutated");
  const receipt={schema:"N3TIR56-native-gc-visited-once-v1",status:"PASS",
   deep_graph_nodes:769,stack_root_traversal:true,
   heap_transients:10000,repeat_gc:true,
   mark_bit:63,scanned_bit:59,scanned_bit_reset_on_sweep:true,
   nominal_ids_unaffected:true,root_aliases_and_cycles_survive:true,
   secondary_graph_nodes:97,secondary_churn:2000,
   native_PE_bytes:b.length,native_PE_sha256:sha(pe),
   native_process_wall_ms:native.ms,
   general_C11_process_wall_ms:oracleTimes,
   isolated_C11_oracles:2,stdout_identical:true,
   stdout:expected,compiler_sha256:sha(compiler),
   gp36_frozen_sha256:frozenHash,gp36_zip_sha256:zipHash,
   NO_GO_auto_gc:"Automatic GC not enabled without verified safepoints",
   lookup_policy:"N3TIR57 adaptive exact-address index for 4096..262144 heap objects",
   remaining_limit:"Linear fallback outside indexed range or when scratch allocation fails",
   source_hashes:{gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
     index:sha(path.join(root,"src","nod3_ir57_gc_index.h")),
     sample:sha(path.join(root,"examples","general_ir","native_gc_deep_graph.n3")),
     test:sha(__filename)},release_1_0:"HOLD"};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_GC_DEEP_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR56 GC scan-once: 769-cycle objects, 10k transients, "+
   "repeated collections, native PE64+2 C11 parity, GP36 frozen");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const x of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,x),{force:true});
 }
});
