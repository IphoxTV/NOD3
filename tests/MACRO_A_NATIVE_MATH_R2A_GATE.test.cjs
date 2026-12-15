"use strict";
/* R2.A: IEEE754 math builtin bridge, real PE64 execution, dual
 * General C11 independent oracles, negative tests and GP36 freeze.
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
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
test("R2.A math PE64: sqrt abs floor ceil, negative runtime and 2 General C11 oracles",()=>{
 assert.ok(vc,"MSVC required for bootstrap and two C11 oracles");
 const gpHash=sha(gp),zipHash=sha(zip);
 const dir=path.join(build,"macro_a_native_math_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,30000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const ccHash=sha(cc);
  const source=path.join(root,"examples","general_ir","native_math_builtin_bridge.n3");
  const pe=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",source,pe],dir);
  assert.equal(r.status,0,"native compile "+r.stderr);
  const native=run(pe,[],dir);
  assert.equal(native.status,0,"native runtime "+native.stderr+" "+native.signal);
  const output=norm(native.stdout);
  const expected=["12","12.5","2","-3","3","-2","0","-0","3.5","true","true","true",""].join("\n");
  assert.equal(output,expected,"numeric semantics changed");

  const cfiles=[path.join(dir,"ir.c"),path.join(dir,"legacy.c")];
  const exes=[path.join(dir,"ir.exe"),path.join(dir,"legacy.exe")];
  for(const [mode,dest] of [["--general-ir",cfiles[0]],["--general-legacy",cfiles[1]]]){
   r=run(cc,[mode,source,dest],dir);
   assert.equal(r.status,0,"General emit "+mode+" "+r.stderr);
  }
  const command=(c,e)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
  const cb=path.join(dir,"oracles.cmd");
  fs.writeFileSync(cb,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",command(cfiles[0],exes[0]),
   "if errorlevel 1 exit /b 43",command(cfiles[1],exes[1]),
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",cb],root,29000);
  assert.equal(r.status,0,"C11 oracle build "+r.stdout+"\n"+r.stderr);
  for(const exe of exes){
   r=run(exe,[],dir);
   assert.equal(r.status,0,"C11 oracle exit "+exe+" "+r.stderr);
   assert.equal(norm(r.stdout),output,"C11 output mismatch "+exe);
  }

  // Runtime must reject negative square roots and non-number any values.
  const negative=path.join(dir,"sqrt_negative.n3");
  fs.writeFileSync(negative,"fn main() -> int { print(sqrt(-4.0)); return 0; }\n");
  const badnum=path.join(dir,"badnum.n3");
  fs.writeFileSync(badnum,'fn main() -> int { let a: any = "oops"; print(abs(a)); return 0; }\n');
  for(const [src,stem] of [[negative,"sqrt_negative"],[badnum,"badnum"]]){
   const target=path.join(dir,stem+".exe");
   r=run(cc,["--ir43-native-tagged",src,target],dir);
   assert.equal(r.status,0,"negative fixture should compile "+r.stderr);
   r=run(target,[],dir);
   assert.equal(r.status,2,stem+" should fail closed");
  }
  // The compiler must reject invalid statically typed input without replacing output.
  const wrongtype=path.join(dir,"wrongtype.n3");
  fs.writeFileSync(wrongtype,"fn main() -> int { print(sqrt(true)); return 0; }\n");
  const sentinel=path.join(dir,"existing.exe");
  fs.writeFileSync(sentinel,"UNCHANGED");
  r=run(cc,["--ir43-native-tagged",wrongtype,sentinel],dir);
  assert.equal(r.status,2,"type mismatch unexpectedly accepted");
  assert.equal(fs.readFileSync(sentinel,"utf8"),"UNCHANGED");

  // No change to historical native tagged output or to GP36 frozen release.
  const demo=path.join(root,"examples","general_ir","native_tagged_integrated.n3");
  const old=path.join(dir,"integrated.exe");
  r=run(cc,["--ir43-native-tagged",demo,old],dir);
  assert.equal(r.status,0,"native tagged historical compile "+r.stderr);
  assert.equal(sha(old),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"historical PE byte mismatch");
  assert.equal(sha(gp),gpHash);assert.equal(sha(zip),zipHash);
  assert.equal(sha(cc),ccHash);
  const receipt={status:"PASS",schema:"NOD3-R2A-native-math-v1",
   builtins:["sqrt","abs","floor","ceil"],dual_c11_oracles:true,
   stdout:output,runtime_negative_exits_2:true,
   compilation_negative_preserves_target:true,legacy_native_pe_byte_identical:true,
   gp36_sha256:gpHash,gp36_zip_sha256:zipHash,
   native_exe_sha256:sha(pe),native_math_header_sha256:sha(path.join(root,"src","nod3_ir60_native_math.h")),
   compiler_sha256:ccHash};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_MATH_R2A_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.A native math sqrt/abs/floor/ceil, C11 x2, negative failures, old PE+GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});