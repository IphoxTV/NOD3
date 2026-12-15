"use strict";
/* N3TIR49: native cached head metadata for segmented list/map objects.
 * Real Windows PE64 vs independently compiled General IR and legacy C11.
 * Checks stable alias, 8193+ list items, 129+ map keys, post-GC survival.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 gp36zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=t=>t.replace(/\r\n/g,"\n");
function run(bin,args,cwd,timeout=20000){
 const started=process.hrtime.bigint();
 const p=cp.spawnSync(bin,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2000000});
 return {...p,elapsed_ms:Number(process.hrtime.bigint()-started)/1e6};
}
const expected=[
 "8193","129","127","128","8192","true","8194","8193","888",
 "true","8194","changed","129","130","true","true","true",
 "888","8193","true","Payload",""
].join("\n");
test("N3TIR49 O(1) list append/len, O(1) map len and cached stable root, GC and General runtime parity",()=>{
 assert.ok(vc,"MSVC toolchain needed for compiler bootstrap and C11 oracles");
 const gpHash=sha(gp36),zipHash=sha(gp36zip);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_native_cached_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  const source=path.join(dir,"cache.n3"),pe=path.join(dir,"cache.exe"),
    irC=path.join(dir,"general_ir.c"),oldC=path.join(dir,"general_legacy.c"),
    irExe=path.join(dir,"general_ir.exe"),oldExe=path.join(dir,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_cached_collections_gc.n3"),source);
  const bootstrap=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,29000);
  assert.equal(r.status,0,"NOD3 compiler build "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",source],dir);
  assert.equal(ir.status,0,"shared IR "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  assert.ok((tree.opt_in_targets||[]).includes("pe64-tagged"));
  const profile=tree.runtime_profiles.pe64_tagged;
  assert.equal(profile.list_append,"cached-tail-constant-segment-traversal");
  assert.equal(profile.list_len,"cached-total-constant-segment-traversal");
  assert.equal(profile.map_len,"cached-total-constant-segment-traversal");
  assert.equal(profile.map_key_equality,"bytes");
  assert.equal(profile.gc_reachability,"transitive-list-map-record-segments");
  r=run(compiler,["--ir43-native-tagged",source,pe],dir);
  assert.equal(r.status,0,"native tagged code emission "+r.stderr);
  const batchPE=path.join(dir,"by_batch.exe");
  r=run("cmd.exe",["/d","/c",
   path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),source,batchPE],dir,15000);
  assert.equal(r.status,0,"linker-free PE batch "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(pe),sha(batchPE),"batch/CLI PE differs");
  const binary=fs.readFileSync(pe);
  assert.equal(binary.toString("ascii",0,2),"MZ");
  const offset=binary.readUInt32LE(0x3c);
  assert.equal(binary.toString("ascii",offset,offset+4),"PE\0\0");
  assert.equal(binary.readUInt16LE(offset+4),0x8664);
  assert.ok(binary.includes(Buffer.from("HeapFree\0","ascii")));
  assert.ok(binary.length<85000,"unexpected direct PE64 size");
  const native=run(pe,[],dir,20000);
  assert.equal(native.status,0,"native runtime "+native.stderr);
  assert.equal(norm(native.stdout),expected,"native cached metadata output");

  for(const [mode,dest] of [["--general-ir",irC],["--general-legacy",oldC]]){
   const compile=run(compiler,[mode,source,dest],dir);
   assert.equal(compile.status,0,mode+" General C11 emit "+compile.stderr);
  }
  const cl=(src,dest)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dest+'" "'+src+'" /link /Brepro';
  const buildOracles=path.join(dir,"build_oracles.cmd");
  fs.writeFileSync(buildOracles,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(irC,irExe),
   "if errorlevel 1 exit /b 43",cl(oldC,oldExe),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",buildOracles],root,29000);
  assert.equal(r.status,0,"two independent General C11 oracle builds "+r.stdout+"\n"+r.stderr);
  const timings={native:native.elapsed_ms};
  for(const [name,exe] of [["general_ir",irExe],["general_legacy",oldExe]]){
   const result=run(exe,[],dir,20000);
   assert.equal(result.status,0,name+" exit "+result.stderr);
   assert.equal(norm(result.stdout),expected,name+" output mismatch");
   timings[name]=result.elapsed_ms;
  }
  const negatives=[
   ["index_oob_after_cache",
    'fn main()->int{let l:list=list();var i:int=0;while(i<258){push(l,i);i=i+1;}print(l[258]);return 0;}'],
   ["index_negative_after_cache",
    'fn main()->int{let l:list=list();var i:int=0;while(i<258){push(l,i);i=i+1;}print(l[-1]);return 0;}'],
   ["map_nonstring_key_after_cache",
    'fn main()->int{let m:map=map();var i:int=0;var k:str="a";while(i<65){set(m,k,i);k=k+"b";i=i+1;}let bad:any=1;print(m[bad]);return 0;}']
  ];
  for(const [name,program] of negatives){
   const input=path.join(dir,name+".n3"),dest=path.join(dir,name+".exe");
   fs.writeFileSync(input,program+"\n");
   const buildNative=run(compiler,["--ir43-native-tagged",input,dest],dir,12000);
   assert.equal(buildNative.status,0,name+" compiler "+buildNative.stderr);
   const out=run(dest,[],dir,12000);
   assert.equal(out.status,2,name+" expected exit2: "+out.status+" "+out.stderr);
  }
  assert.equal(sha(gp36),gpHash,"frozen GP36 compiler changed");
  assert.equal(sha(gp36zip),zipHash,"frozen GP36 ZIP changed");
  const receipt={
   status:"PASS",schema:"N3TIR49-native-head-cache-v1",
   native_pe_bytes:binary.length,native_pe_sha256:sha(pe),
   compiler_sha256:sha(compiler),source_sha256:sha(source),
   list_items_tested:8194,map_pairs_tested:130,
   list_append:"O(1) wrt number of segments from tail cache",
   list_len:"O(1) wrt number of segments from root count",
   map_len:"O(1) wrt number of segments from root count",
   map_insert_and_lookup:"O(n) string-key scan, unchanged",
   tail_caches:"non-owning raw addresses, tagged_next remains GC owner",
   transitive_gc_preserves_reachable_segments:true,
   segment_identity_and_alias_stable:true,
   exact_stdout_parity_two_C11_backends:true,
   negative_runtime_cases:negatives.map(([name])=>name),
   linker_free_batch_byte_identical:true,
   observations_ms:timings,
   timings_note:"One run per executable; illustrative, not a benchmark or speedup claim",
   output:expected,
   frozen_GP36_compiler_sha256:gpHash,frozen_GP36_zip_sha256:zipHash,
   NOD3_1_0:"HOLD",
   sources:{
    list:sha(path.join(root,"src","nod3_ir45_list.h")),
    map:sha(path.join(root,"src","nod3_ir51_hash_map.h")),
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    test:sha(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_CACHED_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR49 cached append/len on 8194 list and 130 map entries; "+
   "PE64+two C11 parity, transitive GC, 3 negatives, GP36 unchanged");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:110});
  for(const name of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,name),{force:true});
 }
});
