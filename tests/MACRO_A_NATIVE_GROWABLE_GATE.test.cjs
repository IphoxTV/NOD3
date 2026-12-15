"use strict";
/* N3TIR48: growable native lists/maps with stable head and GC-safe segments.
 * Compile and execute actual PE64 and both independent General C11 outputs.
 * Historical GP36 and its ZIP remain immutable. Isolated temp directory.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=20000)=>cp.spawnSync(bin,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2400000
});
const norm=t=>t.replace(/\r\n/g,"\n");
const expected=[
 "<Vault>","310","90","0","127","128","129","255","256","309",
 "true","311","999","777","888","true","311","300",
 "updated","90","false","true","91","true","true",
 "777","888","true","Vault","90",""
].join("\n");
test("N3TIR48 growable list/map segments: PE64 native, alias, transitive GC, full C11 observable parity",()=>{
 assert.ok(vc,"MSVC tools needed to rebuild compiler and independent C11 oracles");
 const frozenHash=sha(frozen),zipHash=sha(release);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_native_growable_gate");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const input=path.join(dir,"growable.n3"),pe=path.join(dir,"growable.exe"),
    irC=path.join(dir,"general_ir.c"),legacyC=path.join(dir,"general_legacy.c"),
    irExe=path.join(dir,"general_ir.exe"),legacyExe=path.join(dir,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_growable_containers_gc.n3"),input);
  const bootstrap=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,29000);
  assert.equal(r.status,0,"compiler build "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",input],dir);
  assert.equal(ir.status,0,"typed IR export "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  assert.ok(tree.opt_in_targets.includes("pe64-tagged"));
  assert.equal(tree.runtime_profiles.pe64_tagged.list_growth,true);
  assert.equal(tree.runtime_profiles.pe64_tagged.map_growth,true);
  assert.equal(tree.runtime_profiles.pe64_tagged.gc_reachability,
   "transitive-list-map-record-segments");
  r=run(compiler,["--ir43-native-tagged",input,pe],dir);
  assert.equal(r.status,0,"native PE build "+r.stdout+"\n"+r.stderr);
  const batchPE=path.join(dir,"growable_from_batch.exe");
  r=run("cmd.exe",["/d","/c",
    path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),input,batchPE],dir,17000);
  assert.equal(r.status,0,"linker-free growable batch "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(batchPE),sha(pe),"batch and CLI PE binaries differ");
  const data=fs.readFileSync(pe);
  assert.equal(data.toString("ascii",0,2),"MZ");
  const offset=data.readUInt32LE(0x3c);
  assert.equal(data.toString("ascii",offset,offset+4),"PE\0\0");
  assert.equal(data.readUInt16LE(offset+4),0x8664);
  assert.ok(data.includes(Buffer.from("HeapFree\0","ascii")));
  assert.ok(data.length<90000,"PE code/data unexpectedly large");
  const native=run(pe,[],dir,22000);
  assert.equal(native.status,0,"native PE process "+native.stderr);
  assert.equal(norm(native.stdout),expected,"native growable behavior");

  for(const [mode,file]of [["--general-ir",irC],["--general-legacy",legacyC]]){
   const emit=run(compiler,[mode,input,file],dir);
   assert.equal(emit.status,0,mode+" C11 source "+emit.stderr);
  }
  const batch=path.join(dir,"oracles.cmd");
  const cl=(src,dst)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dst+'" "'+src+'" /link /Brepro';
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(irC,irExe),
   "if errorlevel 1 exit /b 43",cl(legacyC,legacyExe),
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,29000);
  assert.equal(r.status,0,"MSVC C11 oracle builds "+r.stdout+"\n"+r.stderr);
  for(const exe of [irExe,legacyExe]){
   const out=run(exe,[],dir,22000);
   assert.equal(out.status,0,exe+" oracle process "+out.stderr);
   assert.equal(norm(out.stdout),expected,exe+" output differs from native");
  }
  const bad=[
   ["cross_segment_oob",'fn main()->int{let l:list=list();var i:int=0;while(i<130){push(l,i);i=i+1;}print(l[130]);return 0;}'],
   ["cross_segment_negative",'fn main()->int{let l:list=list();var i:int=0;while(i<130){push(l,i);i=i+1;}print(l[-1]);return 0;}'],
   ["map_key_invalid",'fn main()->int{let m:map=map();var i:int=0;var key:str="a";while(i<35){set(m,key,i);key=key+"a";i=i+1;}let k:any=9;print(m[k]);return 0;}']
  ];
  for(const [name,code]of bad){
   const f=path.join(dir,"invalid_"+name+".n3"),exe=path.join(dir,"invalid_"+name+".exe");
   fs.writeFileSync(f,code+"\n");
   const compile=run(compiler,["--ir43-native-tagged",f,exe],dir,12000);
   assert.equal(compile.status,0,name+" native compilation "+compile.stderr);
   const out=run(exe,[],dir,13000);
   assert.equal(out.status,2,name+" failed to exit2: "+out.status+" "+out.stderr);
  }
  assert.equal(sha(frozen),frozenHash,"GP36 compiler mutated");
  assert.equal(sha(release),zipHash,"GP36 ZIP mutated");
  const receipt={
   status:"PASS",schema:"N3TIR48-native-segmented-containers-v1",
   list_count_tested:311,map_entries_tested:91,
   previous_list_cap:128,previous_map_cap:32,
   stable_identity:true,cross_segment_indexing:true,
   cross_segment_update:true,cross_segment_key_search:true,
   append_after_growth:true,duplicate_keys_do_not_grow_map:true,
   container_cycle_survives_gc:true,live_segment_links_marked:true,
   old_segments_not_moved:true,garbage_reclaimed:true,
   memory_used_drops:true,explicit_GC_only:true,
   native_PE_executed:true,general_C11_oracles:2,
   linker_free_batch_byte_identical:true,
   byte_exact_stdout_parity:true,stdout:expected,
   native_pe_bytes:data.length,native_pe_sha256:sha(pe),
   native_compiler_sha256:sha(compiler),
   negative_cases:bad.map(([name])=>name),
   frozen_gp36_sha256:frozenHash,frozen_gp36_zip_sha256:zipHash,
   NOD3_1_0:"HOLD",
   source_hashes:{
    list:sha(path.join(root,"src","nod3_ir45_list.h")),
    map:sha(path.join(root,"src","nod3_ir51_hash_map.h")),
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    gate:sha(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_GROWABLE_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR48 growable lists 311/maps 91; GC transitive, "+
    "2 General oracles, 3 runtime negatives, frozen GP36");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});
  for(const f of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,f),{force:true});
 }
});
