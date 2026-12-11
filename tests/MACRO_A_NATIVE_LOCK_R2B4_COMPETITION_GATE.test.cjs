"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=18000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR70 interprocess lock contention / release and dual C11 comparators",async()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b4_lock_competition");
 fs.mkdirSync(dir,{recursive:true});
 let holder=null;
 try{
  const n3=path.join(root,"examples","general_ir"),hold=path.join(dir,"holder.exe"),native=path.join(dir,"contender.exe");
  for(const [input,out]of [["native_lock_holder.n3",hold],["native_lock_contender.n3",native]]){
   const r=run(cc,["--ir43-native-tagged",path.join(n3,input),out],dir);
   assert.equal(r.status,0,"native emit "+input+": "+r.stderr);
  }
  const c11=[];
  for(const [mode,id] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   let r=run(cc,[mode,path.join(n3,"native_lock_contender.n3"),c],dir);
   assert.equal(r.status,0,id+" C11 emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,22000);
   assert.equal(r.status,0,id+" build "+r.stdout+"\n"+r.stderr);
   c11.push([id,exe]);
  }
  const wd=path.join(dir,"shared");fs.mkdirSync(wd,{recursive:true});
  holder=cp.spawn(hold,[],{cwd:wd,windowsHide:true,stdio:["pipe","pipe","pipe"]});
  const acquired=await Promise.race([
   new Promise((res,rej)=>{let data="";holder.stdout.on("data",x=>{data+=x.toString();if(data.includes("nil"))res(data);});holder.once("error",rej);holder.once("close",c=>rej(Error("holder exited prematurely "+c)));}),
   new Promise((_,rej)=>setTimeout(()=>rej(Error("holder never acquired")),3500))
  ]);
  assert.equal(norm(acquired).slice(0,9),"true\nnil\n","holder failed acquire");
  assert.ok(!holder.killed,"holder exited");
  const apps=[["native",native],...c11];
  for(const [id,exe]of apps){
   let r=run(exe,[],wd);
   assert.equal(r.status,0,id+" contended exit "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),"false\nlock_busy\n",id+" must not acquire lock");
  }
  holder.stdin.end();
  const closed=await Promise.race([
   new Promise((res,rej)=>{holder.once("close",res);holder.once("error",rej);}),
   new Promise((_,rej)=>setTimeout(()=>rej(Error("holder failed exit")),3500))
  ]);
  assert.equal(closed,0,"holder release exit");
  holder=null;
  assert.equal(fs.statSync(path.join(wd,"contended.lock")).size,0);
  for(const [id,exe]of apps){
   let r=run(exe,[],wd);
   assert.equal(r.status,0,id+" after exit "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),"true\nnil\n",id+" must acquire after release");
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B4-interprocess-lock-v1",holders:1,contenders:apps.length,
    busy_returns_map:true,release_after_exit:true,file_unchanged:true,
    dual_general_C11:true,compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_LOCK_R2B4_COMPETITION_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR70 lock: native holder, 3 contenders blocked; all acquire after holder exits");
 }finally{
  if(holder){try{holder.stdin.end();holder.kill();}catch{}}
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:170});
 }
});