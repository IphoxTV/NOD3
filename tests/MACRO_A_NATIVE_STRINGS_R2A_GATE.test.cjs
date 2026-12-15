"use strict";
/* R2.A native string bridge: byte-accurate lower/contains/slice, managed
 * string retention, negative cases, two C11 oracles and frozen GP36.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
const golden="aabbzz 123\nAaBbZz 123\ntrue\ntrue\nfalse\ntrue\ntrue\nfalse\nbbzz\n\n\nbcd\nhello\n123\ntrue\n";
test("R2.A string PE64: lower contains slice, managed roots, 2 General C11 oracles",()=>{
 assert.ok(vc,"MSVC compiler needed to build independent oracles");
 const gpHash=sha(gp),zipHash=sha(zip);
 const dir=path.join(build,"macro_a_native_strings_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const ccHash=sha(cc),source=path.join(root,"examples","general_ir","native_string_builtin_bridge.n3");
  const pe=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",source,pe],dir);
  assert.equal(r.status,0,"native emit "+r.stderr);
  r=run(pe,[],dir);
  assert.equal(r.status,0,"native runtime "+r.stderr+" "+r.signal);
  const output=norm(r.stdout);
  assert.equal(output,golden,"string semantics mismatch");
  const cfiles=[path.join(dir,"ir.c"),path.join(dir,"legacy.c")];
  const exes=[path.join(dir,"ir.exe"),path.join(dir,"legacy.exe")];
  for(const [mode,dest] of [["--general-ir",cfiles[0]],["--general-legacy",cfiles[1]]]){
   r=run(cc,[mode,source,dest],dir);
   assert.equal(r.status,0,"General source "+mode+" "+r.stderr);
  }
  const command=(c,e)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
  const cb=path.join(dir,"oracles.cmd");
  fs.writeFileSync(cb,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",command(cfiles[0],exes[0]),
   "if errorlevel 1 exit /b 43",command(cfiles[1],exes[1]),
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",cb],root,28000);
  assert.equal(r.status,0,"C11 compiler "+r.stdout+"\n"+r.stderr);
  for(const exe of exes){
   r=run(exe,[],dir);
   assert.equal(r.status,0,"C11 runtime "+r.stderr);
   assert.equal(norm(r.stdout),output,"C11 semantic mismatch "+exe);
  }
  for(const [id,src] of [
   ["backwards",'fn main()->int { print(slice("abc",2,1)); return 0; }\n'],
   ["past_end",'fn main()->int { print(slice("abc",0,4)); return 0; }\n'],
   ["negative",'fn main()->int { print(slice("abc",-1,2)); return 0; }\n'],
   ["not_text",'fn main()->int { let x: any = 1; print(lower(x)); return 0; }\n']
  ]){
   const file=path.join(dir,id+".n3"),dest=path.join(dir,id+".exe");
   fs.writeFileSync(file,src);
   r=run(cc,["--ir43-native-tagged",file,dest],dir);
   assert.equal(r.status,0,id+" should compile "+r.stderr);
   r=run(dest,[],dir);
   assert.equal(r.status,2,id+" must fail closed");
  }
  const invalid=path.join(dir,"invalid.n3"),sentinel=path.join(dir,"old.exe");
  fs.writeFileSync(invalid,'fn main()->int { print(lower(1)); return 0; }\n');
  fs.writeFileSync(sentinel,"PRESERVED");
  r=run(cc,["--ir43-native-tagged",invalid,sentinel],dir);
  assert.equal(r.status,2,"invalid builtin type accepted");
  assert.equal(fs.readFileSync(sentinel,"utf8"),"PRESERVED");
  const integrated=path.join(dir,"integrated.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),integrated],dir);
  assert.equal(r.status,0,"integrated baseline emit "+r.stderr);
  assert.equal(sha(integrated),sha(path.join(build,"nod3_tagged_integrated_demo.exe")));
  assert.equal(sha(gp),gpHash);assert.equal(sha(zip),zipHash);assert.equal(sha(cc),ccHash);
  const receipt={status:"PASS",schema:"NOD3-R2A-native-strings-v1",builtins:["lower","contains","slice"],
   stdout:output,dual_general_c11:true,negative_runtime:true,negative_compile:true,
   historical_pe_byte_identical:true,native_pe_sha256:sha(pe),
   gp36_sha256:gpHash,gp36_zip_sha256:zipHash,
   source_sha256:sha(source),header_sha256:sha(path.join(root,"src","nod3_ir61_native_strings.h"))};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_STRINGS_R2A_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.A native strings lower/contains/slice; 2 C11, negatives, old PE and GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});