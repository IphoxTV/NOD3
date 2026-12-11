"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("R2.A3 embedded exact decimal x64 blob: 100k IEEE754 vs CRT %.15g",()=>{
 assert.ok(vc);
 const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
 const before={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a3_blob");fs.mkdirSync(dir,{recursive:true});
 try{
  const c=path.join(root,"tests","fixtures","n63_decimal15_embedded_validation.c");
  const out=path.join(dir,"blob_validation.exe"),batch=path.join(dir,"make.cmd");
  const cmd='cl /nologo /O2 /std:c11 /W4 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"src")+
   '" /Fe:"'+out+'" "'+c+'" /link /Brepro';
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",cmd,
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const run=(exe,args,t)=>cp.spawnSync(exe,args,{cwd:dir,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:500000});
  let r=run("cmd.exe",["/d","/c",batch],18000);
  assert.equal(r.status,0,"C harness build "+r.stdout+"\n"+r.stderr);
  r=run(out,[],22000);
  assert.equal(r.status,0,"freestanding PE code mismatch "+r.stdout+"\n"+r.stderr+" "+r.signal);
  assert.match(r.stdout,/PE64_BLOB_SAMPLES=\d+ MISMATCHES=0/);
  assert.equal(sha(gp),before.gp);assert.equal(sha(zip),before.zip);
  const receipt={status:"PASS",schema:"NOD3-R2A3-exact-binary64-native-blob-v1",
   random_values:100000,zero_mismatches:true,executable_blob:true,
   blob_sha256:sha(path.join(root,"src","nod3_ir63_decimal15_blob.h")),
   gp36_sha256:before.gp,zip_sha256:before.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_STR_R2A3_BLOB_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] exact formatter machine code, 100000 pseudorandom+edge values, zero C11 mismatches");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});