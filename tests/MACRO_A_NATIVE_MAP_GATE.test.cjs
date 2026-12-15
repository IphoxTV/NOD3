"use strict";
/* N3TIR46 integration: native tagged maps and transitive GC vs two
 * independently compiled General C11 oracles. Preserve frozen GP36.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=t=>t.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2000000
});
const expected=[
 "map","0","Ada","true","false","nil","1","Eve","1","true","9",
 "map","list","inner","true","inner","true","true","inner","Eve","70",""
].join("\n");
test("N3TIR46 native maps: string key equality, overwrite, alias, cycles and transitive GC",()=>{
 assert.ok(vc,"MSVC required only for compiler bootstrap and C11 oracles");
 const gpHash=sha(gp36),zipHash=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_native_map_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  const source=path.join(dir,"maps.n3"),native=path.join(dir,"native.exe"),
      strictC=path.join(dir,"general_ir.c"),legacyC=path.join(dir,"general_legacy.c"),
      strictExe=path.join(dir,"general_ir.exe"),legacyExe=path.join(dir,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_map_transitive_gc.n3"),source);
  const bootstrap=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,30000);
  assert.equal(r.status,0,"NOD3 compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",source],dir);
  assert.equal(ir.status,0,"IR canonical JSON "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  assert.ok((tree.opt_in_targets||[]).includes("pe64-tagged"),
    "native map target missing from IR");
  assert.ok(tree.runtime_profiles.pe64_tagged.objects.includes("maps"));
  assert.equal(tree.runtime_profiles.pe64_tagged.map_segment_capacity,32);
  assert.equal(tree.runtime_profiles.pe64_tagged.map_growth,true);
  const operations=tree.functions.flatMap(f=>f.ops);
  for(const name of ["map","set","get","has","gc"])
   assert.ok(operations.some(op=>op.op==="builtin"&&op.builtin===name),
    name+" missing from shared IR");
  r=run(compiler,["--ir43-native-tagged",source,native],dir);
  assert.equal(r.status,0,"native PE map compilation "+r.stdout+"\n"+r.stderr);
  const byBatch=path.join(dir,"native_by_batch.exe");
  r=run("cmd.exe",["/d","/c",
    path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),source,byBatch],dir,17000);
  assert.equal(r.status,0,"linker-free tagged map batch "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(byBatch),sha(native),"batch PE differs from CLI PE");
  const binary=fs.readFileSync(native);
  assert.equal(binary.toString("ascii",0,2),"MZ");
  const at=binary.readUInt32LE(0x3c);
  assert.equal(binary.toString("ascii",at,at+4),"PE\0\0");
  assert.equal(binary.readUInt16LE(at+4),0x8664);
  assert.ok(binary.includes(Buffer.from("HeapFree\0","ascii")));
  /* N3TIR57 adds an optional GC object index to this PE64. Keep a
   * bounded artifact-size gate, but not the obsolete pre-index 45 KB cap. */
  assert.ok(binary.length<55000,"native map PE unexpectedly large");
  const nativeOut=run(native,[],dir,17000);
  assert.equal(nativeOut.status,0,"native map process exit "+nativeOut.stderr);
  assert.equal(norm(nativeOut.stdout),expected,"native map output");
  for(const [mode,dst]of [["--general-ir",strictC],["--general-legacy",legacyC]]){
   r=run(compiler,[mode,source,dst],dir);
   assert.equal(r.status,0,mode+" C11 source "+r.stderr);
  }
  const batch=path.join(dir,"oracles.cmd");
  const cl=(file,out)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+out+'" "'+file+'" /link /Brepro';
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 42",cl(strictC,strictExe),
    "if errorlevel 1 exit /b 43",cl(legacyC,legacyExe),
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,28000);
  assert.equal(r.status,0,"independent General oracles "+r.stdout+"\n"+r.stderr);
  for(const exe of [strictExe,legacyExe]){
   const o=run(exe,[],dir,16000);
   assert.equal(o.status,0,exe+" exit "+o.stderr);
   assert.equal(norm(o.stdout),expected,exe+" output differs");
  }
  const negative=[
   ["wrong_dynamic_key",
    'fn main()->int{let m:map=map();let key:any=9;set(m,key,1);return 0;}',
    "runtime"],
   ["has_on_list",
    'fn main()->int{let a:any=list();print(has(a,"a"));return 0;}',
    "runtime"],
   ["bad_dynamic_index",
    'fn main()->int{let m:map=map();let key:any=4;print(m[key]);return 0;}',
    "runtime"],
   ["bad_key_after_growth",
    'fn main()->int{let m:map=map();var i:int=0;var key:str="a";while(i<33){set(m,key,i);key=key+"a";i=i+1;}let bad:any=9;print(get(m,bad));return 0;}',
    "runtime"],
   ["unsupported_abs_builtin",
    'fn main()->int{print(abs(-2));return 0;}',
    "compile"],
   ["unsupported_split_builtin",
    'fn main()->int{print(split("ab","b"));return 0;}',
    "compile"]
  ];
  for(const[name,code,kind]of negative){
   const input=path.join(dir,"invalid_"+name+".n3"),
      dest=path.join(dir,"invalid_"+name+".exe");
   fs.writeFileSync(input,code+"\n");
   if(kind==="compile")fs.writeFileSync(dest,"PRESERVE-PE-DATA");
   const compile=run(compiler,["--ir43-native-tagged",input,dest],dir);
   if(kind==="compile"){
    assert.notEqual(compile.status,0,name+" accepted");
    assert.equal(fs.readFileSync(dest,"utf8"),"PRESERVE-PE-DATA");
   }else{
    assert.equal(compile.status,0,name+" compilation rejected "+compile.stderr);
    const exe=run(dest,[],dir,15000);
    assert.equal(exe.status,2,name+" expected fail-closed exit2; got "+exe.status+" "+exe.stderr);
   }
  }
  assert.equal(sha(gp36),gpHash,"frozen GP36 compiler changed");
  assert.equal(sha(zip),zipHash,"frozen GP36 release changed");
  const receipt={
   status:"PASS",schema:"N3TIR46-native-map-v1",target:"pe64-tagged",
   heap_objects:["strings","lists","maps"],map_segment_capacity:32,
   list_segment_capacity:128,map_growth:true,list_growth:true,
   map_keys:"tagged strings compared by length and bytes",map_overwrite:true,
   identity_and_alias:true,cyclic_containers:true,
   gc:"explicit conservative stack-roots with transitive list/map closure",
   nested_string_references_preserved:true,garbage_reclaimed:true,
   memory_used_decreased:true,stdout_parity:true,stdout:expected,
   native_pe_bytes:binary.length,native_pe_sha256:sha(native),
   native_PE64_executed:true,general_C11_executables_verified:2,
   batch_without_C_toolchain_byte_identical:true,
   negatives:negative.map(([name,,kind])=>({name,kind})),
   compiler_sha256:sha(compiler),frozen_gp36_sha256:gpHash,
   frozen_gp36_zip_sha256:zipHash,NOD3_1_0:"HOLD",
   limitations:["maps use 32-entry segments plus a 256-bucket indexed root",
    "fixed bucket count; worst-case collision lookup linear",
    "lists use 128-item segments","explicit conservative GC only",
    "no production PE hardening"],
   sources:{
    map:sha(path.join(root,"src","nod3_ir51_hash_map.h")),
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    emitter:sha(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    test:sha(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_MAP_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR46 PE64 native maps, nested list/map GC, 2 General oracles, "+
    negative.length+" negative paths; frozen GP36");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
