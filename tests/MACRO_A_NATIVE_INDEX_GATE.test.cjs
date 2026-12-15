"use strict";
/* N3TIR51 acceptance: whole-map indexed lookup in direct native PE64.
 * Real execution vs two independent General C11 outputs; exact collisions,
 * key equality from different strings, aliases, GC, cycle and >2k keys.
 * Build uses MSVC only to compile NOD3 and independent C11 reference apps.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const normalize=s=>s.replace(/\r\n/g,"\n");
const run=(bin,args,cwd,timeout=20000)=>cp.spawnSync(bin,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1200000});
const expected=[
 "11","22","true","new","22",
 "true","true","0","195",
 "2051","0","2047","2096128","2051","-7",
 "false","map","Vault",""
].join("\n");
function hashKey(text){
 let h=5381>>>0;
 for(const ch of Buffer.from(text,"utf8"))h=(Math.imul(h,33)+ch)>>>0;
 return h&255;
}
test("N3TIR51 indexed PE64 map: collision chains, exact UTF-8 string equality, GC, C11 parity and frozen GP36",()=>{
 assert.ok(vc,"MSVC required to bootstrap compiler and independent C11 oracle builds");
 assert.equal(hashKey("aa"),hashKey("hz"),"fixture must force a genuine bucket collision");
 const frozenSha=sha(frozen),zipSha=sha(zip);
 const dir=path.join(build,"macro_a_native_index_gate");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const src=path.join(dir,"indexed_map.n3"),native=path.join(dir,"native.exe");
  const cIR=path.join(dir,"general_ir.c"),cLegacy=path.join(dir,"general_legacy.c");
  const exeIR=path.join(dir,"general_ir.exe"),exeLegacy=path.join(dir,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_indexed_map_gc.n3"),src);
  const bootstrap=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",src],dir,12000);
  assert.equal(ir.status,0,"canonical IR "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  if(!(tree.opt_in_targets||[]).includes("pe64-tagged")){
   const why=run(compiler,["--ir43-native-tagged",src,native],dir,12000);
   throw new Error("tagged native target unavailable: "+why.stderr+
     " literals="+(tree.string_literals||[]).length+" records="+
     (tree.record_types||[]).length);
  }
  const profile=tree.runtime_profiles.pe64_tagged;
  assert.equal(profile.map_index,"djb2-32-bucket256-linked-collisions");
  assert.equal(profile.map_key_equality,"bytes");
  assert.equal(profile.map_insert_search,"indexed-exact-string-equality");
  assert.equal(profile.map_lookup_worst_case,"linear-collisions");
  assert.equal(profile.gc_reachability,"transitive-list-map-record-segments");
  r=run(compiler,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"direct AMD64 PE64 emission "+r.stderr);
  const fromBatch=path.join(dir,"batch.exe");
  r=run("cmd.exe",["/d","/c",
    path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),src,fromBatch],dir,15000);
  assert.equal(r.status,0,"batch native emit "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(native),sha(fromBatch),"batch must generate byte-identical native PE");
  const pe=fs.readFileSync(native);
  assert.equal(pe.toString("ascii",0,2),"MZ");
  const off=pe.readUInt32LE(0x3c);
  assert.equal(pe.toString("ascii",off,off+4),"PE\0\0");
  assert.equal(pe.readUInt16LE(off+4),0x8664);
  assert.ok(pe.includes(Buffer.from("HeapFree\0","ascii")),"GC HeapFree import absent");
  assert.ok(pe.length<90000,"unexpected native PE size");
  r=run(native,[],dir,19000);
  assert.equal(r.status,0,"native execution: "+r.stderr);
  assert.equal(normalize(r.stdout),expected,"native result differs from golden");
  for(const[mode,dst] of [["--general-ir",cIR],["--general-legacy",cLegacy]]){
   const c=run(compiler,[mode,src,dst],dir);
   assert.equal(c.status,0,mode+" emit "+c.stderr);
  }
  const cl=(src,dst)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dst+'" "'+src+'" /link /Brepro';
  const batch=path.join(dir,"oracles.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(cIR,exeIR),
   "if errorlevel 1 exit /b 43",cl(cLegacy,exeLegacy),
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,29000);
  assert.equal(r.status,0,"compile two independent General C11 programs "+r.stdout+"\n"+r.stderr);
  for(const exe of [exeIR,exeLegacy]){
   const result=run(exe,[],dir,19000);
   assert.equal(result.status,0,"C11 oracle "+exe+" "+result.stderr);
   assert.equal(normalize(result.stdout),expected,exe+" output mismatch");
  }
  const errors=[
   ["invalid_key_type_after_index",
    'fn main()->int{let m:map=map();set(m,"aa",1);set(m,"hz",2);let k:any=3;print(m[k]);return 0;}'],
   ["invalid_set_key_after_index",
    'fn main()->int{let m:map=map();let k:any=false;set(m,k,1);return 0;}'],
   ["unrelated_container_has",
    'fn main()->int{let l:any=list();print(has(l,"aa"));return 0;}']
  ];
  for(const [name,code]of errors){
   const input=path.join(dir,name+".n3"),target=path.join(dir,name+".exe");
   fs.writeFileSync(input,code+"\n");
   const b=run(compiler,["--ir43-native-tagged",input,target],dir);
   assert.equal(b.status,0,name+" compile "+b.stderr);
   const out=run(target,[],dir,13000);
   assert.equal(out.status,2,name+" must fail closed with exit2");
  }
  assert.equal(sha(frozen),frozenSha,"frozen GP36 compiler mutated");
  assert.equal(sha(zip),zipSha,"frozen GP36 ZIP mutated");
  const receipt={
   schema:"N3TIR51-native-indexed-map-v1",status:"PASS",
   bucket_count:256,hash:"djb2-32",bucket_collisions_verified:[["aa","hz",hashKey("aa")]],
   equality:"exact length and UTF-8 byte comparison after bucket lookup",
   map_entries_tested:2051,full_readback_count:2048,
   alias_identity:true,duplicate_key_overwrite:true,
   transitive_gc_with_indexed_map:true,cycles_preserved:true,
   heap_budget_bytes:67108864,seeded_negative_runtime_paths:errors.map(([name])=>name),
   executable_bytes:pe.length,pe_sha256:sha(native),
   native_executed:true,independent_C11_oracles:2,exact_stdout:expected,
   linker_free_batch_byte_identical:true,
   compiler_sha256:sha(compiler),frozen_gp36_sha256:frozenSha,
   frozen_gp36_zip_sha256:zipSha,
   limitations:["index 256 buckets fixed, worst-case collisions O(n)",
    "map index pointers are non-owning; GC follows the tagged segment chain",
    "conservative explicit GC","no production PE hardening","NOD3 1.0 HOLD"],
   source_hashes:{map:sha(path.join(root,"src","nod3_ir51_hash_map.h")),
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    emitter:sha(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    fixture:sha(path.join(root,"examples","general_ir","native_indexed_map_gc.n3")),
    test:sha(__filename)}
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_INDEX_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR51 indexed native PE64 map; 2051 keys, 2 C11 oracles, "+
    "forced hash collision, transitive GC, 3 negatives, frozen GP36");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
