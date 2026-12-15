"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_lock_one_per_process.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=24000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR70 lock: one claim per process, file stays intact, 2 General C11, frozen GP36",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b4_lock");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,30000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const current=sha(cc),native=path.join(dir,"native.exe"),golden="true\ntrue\nnil\nfalse\nlock_already_held\nfalse\nfalse\n";
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"compile "+r.stdout+"\n"+r.stderr);
  const evaluate=(exe,who)=>{
   const cwd=path.join(dir,who);fs.mkdirSync(cwd,{recursive:true});
   let rr=run(exe,[],cwd,15000);
   assert.equal(rr.status,0,who+" runtime "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
   assert.equal(norm(rr.stdout),golden,who+" stdout");
   assert.equal(fs.statSync(path.join(cwd,"shared.lock")).size,0,who+" lock payload after process exit");
   assert.ok(!fs.existsSync(path.join(cwd,"other.lock")),who+" second lock unexpectedly created");
  };
  evaluate(native,"native");
  for(const [mode,who] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,who+".c"),exe=path.join(dir,who+".exe"),bat=path.join(dir,who+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,who+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,23000);
   assert.equal(r.status,0,who+" build "+r.stdout+"\n"+r.stderr);
   evaluate(exe,who);
  }
  assert.equal(sha(cc),current);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B4-native-lock-smoke-v1",
    one_lock_per_process:true,lock_handle_persists_until_exit:true,
    dual_general_C11:true,compiler_sha256:current,gp36_sha256:frozen.gp,
    gp36_zip_sha256:frozen.zip,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_LOCK_R2B4_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR70 native lock is one per process, two C11, GP36/ZIP unchanged");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});