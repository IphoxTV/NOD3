"use strict";
/* N3TIR52: native keys(map) -> growable list, insertion-order parity with
 * General C11, across 5+ segmented map regions and after a full GC.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),
 compiler=path.join(build,"nod3c_unified.exe");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=16000)=>cp.spawnSync(bin,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1500000});
const expected=["list","142","aa","hz","ax","33","129","141","142",
 "99","22","true","true","true","true","aa","142","142",""].join("\n");
test("N3TIR52 native map key enumeration: insertion order, 140+ entries, GC, 2 General C11 oracles",()=>{
 assert.ok(vc,"MSVC needed for compiler bootstrap and two C11 reference applications");
 const gpHash=sha(frozen),gpZip=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_map_enum_gate");fs.mkdirSync(work,{recursive:true});
 try{
  const input=path.join(work,"enumerate.n3"),native=path.join(work,"enumerate.exe"),
   irC=path.join(work,"general_ir.c"),legC=path.join(work,"general_legacy.c"),
   irE=path.join(work,"general_ir.exe"),legE=path.join(work,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_map_enumeration_gc.n3"),input);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",input],work);
  assert.equal(ir.status,0,"typed IR "+ir.stderr);
  const doc=JSON.parse(ir.stdout);
  assert.ok((doc.opt_in_targets||[]).includes("pe64-tagged"),
    "native PE64 opt-in missing");
  assert.equal(doc.runtime_profiles.pe64_tagged.map_enumeration,
    "insertion-order-managed-list");
  r=run(compiler,["--ir43-native-tagged",input,native],work);
  assert.equal(r.status,0,"native PE64 generation "+r.stderr);
  const binary=fs.readFileSync(native);
  assert.equal(binary.toString("ascii",0,2),"MZ");
  const peoff=binary.readUInt32LE(0x3c);
  assert.equal(binary.toString("ascii",peoff,peoff+4),"PE\0\0");
  assert.equal(binary.readUInt16LE(peoff+4),0x8664);
  assert.ok(binary.length<85000,"native PE too large");
  r=run(native,[],work,20000);
  assert.equal(r.status,0,"native executable exit "+r.stderr);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),expected,"native enumeration");
  for(const [mode,dest] of [["--general-ir",irC],["--general-legacy",legC]]){
   r=run(compiler,[mode,input,dest],work);
   assert.equal(r.status,0,mode+" C11 emit "+r.stderr);
  }
  const cl=(c,exe)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
  const buildC=path.join(work,"build_c11.cmd");
  fs.writeFileSync(buildC,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(irC,irE),
   "if errorlevel 1 exit /b 43",cl(legC,legE),
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",buildC],root,29000);
  assert.equal(r.status,0,"independent General C11 builds "+r.stdout+"\n"+r.stderr);
  for(const exe of [irE,legE]){
   const out=run(exe,[],work,16000);
   assert.equal(out.status,0,exe+" status "+out.stderr);
   assert.equal(out.stdout.replace(/\r\n/g,"\n"),expected,exe+" stdout mismatch");
  }
  const errors=[
   ["dynamic_non_map",
    'fn main()->int{let v:any=list();print(len(keys(v)));return 0;}',
    "runtime"],
   ["static_non_map",
    'fn main()->int{let v:list=list();print(len(keys(v)));return 0;}',
    "compile"]
  ];
  for(const [name,program,kind]of errors){
   const src=path.join(work,name+".n3"),exe=path.join(work,name+".exe");
   fs.writeFileSync(src,program+"\n");
   if(kind==="compile")fs.writeFileSync(exe,"KEEP-PE");
   const b=run(compiler,["--ir43-native-tagged",src,exe],work);
   if(kind==="compile"){
    assert.notEqual(b.status,0,name+" unexpectedly compiles");
    assert.equal(fs.readFileSync(exe,"utf8"),"KEEP-PE",
     "failed compile overwrote existing target");
   }else{
    assert.equal(b.status,0,name+" compile "+b.stderr);
    const fail=run(exe,[],work);
    assert.equal(fail.status,2,name+" must fail with exit 2");
   }
  }
  assert.equal(sha(frozen),gpHash,"GP36 frozen EXE altered");
  assert.equal(sha(zip),gpZip,"GP36 frozen ZIP altered");
  const receipt={
   schema:"N3TIR52-native-map-enumeration-v1",status:"PASS",
   map_pairs:142,map_segments:5,
   collision_bucket:"aa and hz share djb2 modulo 256",
   native_enumeration_order:"source insertion order, independent of hash bucket",
   native_list_growth:true,GC_keys_reachable_after_collection:true,
   alias_overwrite_no_new_entry:true,
   native_PE_bytes:binary.length,native_PE_sha256:sha(native),
   C11_oracles:2,full_stdout_parity:true,
   negative_paths:errors.map(([name,,kind])=>({name,kind})),
   compiler_sha256:sha(compiler),GP36_SHA256:gpHash,GP36_ZIP_SHA256:gpZip,
   NOD3_1_0:"HOLD",
   source_hashes:{
    map:sha(path.join(root,"src","nod3_ir51_hash_map.h")),
    enumeration:sha(path.join(root,"src","nod3_ir52_map_enumeration.h")),
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    test:sha(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ENUMERATION_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR52 native map enumeration: 142 ordered entries, 2 C11 oracles, "+
   "GC, dynamic type rejection, GP36 frozen");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:160});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
