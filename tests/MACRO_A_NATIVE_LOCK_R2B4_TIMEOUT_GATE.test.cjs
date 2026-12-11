"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=16000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR70 lock validation and 50ms real Windows contention, compared to both C11",async()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b4_lock_timeout");
 fs.mkdirSync(dir,{recursive:true});
 let holder=null;
 try{
  const scripts=path.join(root,"examples","general_ir");
  const native={};
  for(const [name,file] of [["invalid","native_lock_invalid_timeout.n3"],["wait","native_lock_timed_wait.n3"],["holder","native_lock_holder.n3"]]){
   const exe=path.join(dir,name+".exe");
   const r=run(cc,["--ir43-native-tagged",path.join(scripts,file),exe],dir);
   assert.equal(r.status,0,name+" native compile "+r.stdout+"\n"+r.stderr);
   native[name]=exe;
  }
  const binaries=[];
  for(const [mode,who]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const entries={};
   for(const [name,file] of [["invalid","native_lock_invalid_timeout.n3"],["wait","native_lock_timed_wait.n3"]]){
    const stem=who+"_"+name,c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
    let r=run(cc,[mode,path.join(scripts,file),c],dir);assert.equal(r.status,0,stem+" emit "+r.stderr);
    const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
    fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
    r=run("cmd.exe",["/d","/c",bat],root,22000);
    assert.equal(r.status,0,stem+" C11 compile "+r.stdout+"\n"+r.stderr);
    entries[name]=exe;
   }
   binaries.push([who,entries]);
  }
  const golden="false\ninvalid_timeout\nfalse\ninvalid_timeout\nfalse\ninvalid_timeout\nfalse\ninvalid_path\ntrue\nnil\nfalse\nlock_already_held\n";
  for(const [who,exes]of [["native",native],...binaries]){
   const cwd=path.join(dir,"validation_"+who);fs.mkdirSync(cwd,{recursive:true});
   let r=run(exes.invalid,[],cwd);
   assert.equal(r.status,0,who+" invalid runtime "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),golden,who+" invalid results");
   assert.ok(!fs.existsSync(path.join(cwd,"untouched.lock")),"invalid timeout touched file");
   assert.equal(fs.statSync(path.join(cwd,"owned.lock")).size,0);
   assert.ok(!fs.existsSync(path.join(cwd,"another.lock")));
  }
  const cwd=path.join(dir,"timed");fs.mkdirSync(cwd,{recursive:true});
  holder=cp.spawn(native.holder,[],{cwd,windowsHide:true,stdio:["pipe","pipe","pipe"]});
  const ready=await Promise.race([
   new Promise((resolve,reject)=>{let out="";holder.stdout.on("data",x=>{out+=x.toString();if(out.includes("true"))resolve(out)});holder.once("error",reject)}),
   new Promise((_,reject)=>setTimeout(()=>reject(Error("holder start timeout")),4000))
  ]);
  assert.match(ready,/true/);
  for(const [who,exes]of [["native",native],...binaries]){
   const start=Date.now(),r=run(exes.wait,[],cwd);
   const elapsed=Date.now()-start;
   assert.equal(r.status,0,who+" timed contender "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),"false\nlock_busy\n",who+" must return lock_busy");
   assert.ok(elapsed>=35&&elapsed<4000,who+" must wait about 50ms, got "+elapsed);
  }
  holder.stdin.end();
  const stopped=await Promise.race([
   new Promise((resolve,reject)=>{holder.once("close",resolve);holder.once("error",reject)}),
   new Promise((_,reject)=>setTimeout(()=>reject(Error("holder failed to exit")),4000))
  ]);
  assert.equal(stopped,0);holder=null;
  for(const [who,exes]of [["native",native],...binaries]){
   const r=run(exes.wait,[],cwd);
   assert.equal(r.status,0,who+" after release "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),"true\nnil\n",who+" acquisition after release");
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B4-lock-timeout-v1",
   cases:["negative","too_large","fractional","empty_path","valid","already_held","timed_50ms"],
   dual_C11_parity:true,process_handoff:true,mutex_duration_observed:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_LOCK_R2B4_TIMEOUT_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR70 invalid timeout/path maps, actual 50ms waits, dual C11 and release/reclaim");
 }finally{
  if(holder){try{holder.stdin.end();holder.kill()}catch{}}
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:180});
 }
});