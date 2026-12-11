"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const source=path.join(root,"examples","general_ir","native_split_join_utf8_gc.n3");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
const golden="5\nCittà🙂\nCAFÉ\n漢字\nCittà🙂/CAFÉ/漢字//\nà\ntrue\nCittà🙂-CAFÉ-漢字--\ntrue\n";
test("R2.A2 split/join UTF-8 byte semantics, auto-GC roots and dual C11 reduced case",()=>{
 assert.ok(vc,"MSVC required for General C11");
 const baseline={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a2_utf8_gc");fs.mkdirSync(dir,{recursive:true});
 try{
  const target=path.join(dir,"auto.exe");
  let r=run(cc,["--ir59-native-auto-gc",source,target],dir);
  assert.equal(r.status,0,"auto compile "+r.stderr);
  r=run(target,[],dir,20000);
  assert.equal(r.status,0,"auto runtime "+r.stderr+" signal="+r.signal);
  assert.equal(norm(r.stdout),golden,"UTF-8 native mismatch");
  const historical=path.join(dir,"old.exe");
  r=run(cc,["--ir43-native-tagged",source,historical],dir);
  assert.equal(r.status,0,"old compile "+r.stderr);
  r=run(historical,[],dir,20000);
  assert.equal(r.status,2,"old backend should exhaust 64MiB");
  const reduced=path.join(dir,"reduced.n3");
  fs.writeFileSync(reduced,fs.readFileSync(source,"utf8").replace("88000","10000")
    .replace("3000000","30000000"));
  const oldSmall=path.join(dir,"old_small.exe");
  r=run(cc,["--ir43-native-tagged",reduced,oldSmall],dir);
  assert.equal(r.status,0,"reduced old compile "+r.stderr);
  r=run(oldSmall,[],dir);
  assert.equal(r.status,0,"reduced old runtime "+r.stderr);
  assert.equal(norm(r.stdout),golden);
  for(const [mode,stem] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe");
   r=run(cc,[mode,reduced,c],dir);
   assert.equal(r.status,0,stem+" emit "+r.stderr);
   const boot=path.join(dir,stem+".cmd");
   const command='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
    command,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",boot],root,20000);
   assert.equal(r.status,0,stem+" C11 compile "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],dir,20000);
   assert.equal(r.status,0,stem+" C11 run "+r.stderr);
   assert.equal(norm(r.stdout),golden,stem+" UTF-8 output");
  }
  assert.equal(sha(cc),baseline.cc);assert.equal(sha(gp),baseline.gp);assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2A2-native-split-join-utf8-gc-v1",
    utf8_bytes:true,segments_and_trailing_empty:true,auto_allocations:88000,
    native_auto_exit:0,manual_exit:2,reduced_dual_c11:true,
    compiler_sha256:baseline.cc,gp36_sha256:baseline.gp,gp36_zip_sha256:baseline.zip,
    native_pe_sha256:sha(target),source_sha256:sha(source)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_SPLIT_JOIN_R2A2_UTF8_GC_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.A2 UTF-8 native split/join, 88k auto-GC allocations, dual C11 parity");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});
