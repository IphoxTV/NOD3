"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_atomic_lock_auto_gc.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=20000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR71 atomic+lock integrated: structured results survive 88k allocations and dual General C11",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b4_atomic_lock_gc");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,30000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const current=sha(cc),auto=path.join(dir,"auto.exe"),manual=path.join(dir,"manual.exe");
  for(const [mode,exe] of [["--ir59-native-auto-gc",auto],["--ir43-native-tagged",manual]]){
   r=run(cc,[mode,src,exe],dir);
   assert.equal(r.status,0,mode+" compile "+r.stdout+"\n"+r.stderr);
  }
  const golden="true\ntrue\ntrue\ntrue\n9\ntrue\nfalse\nlock_already_held\nVALUE🙂\ntrue\n";
  const evaluate=(exe,id,status,out)=>{
   const cwd=path.join(dir,id);fs.mkdirSync(cwd,{recursive:true});
   fs.writeFileSync(path.join(cwd,"state.txt"),"BEFORE");
   let rr=run(exe,[],cwd,19000);
   assert.equal(rr.status,status,id+" runtime "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
   if(out!==null)assert.equal(norm(rr.stdout),out,id+" output");
   assert.equal(fs.readFileSync(path.join(cwd,"state.txt"),"utf8"),"VALUE🙂",id+" atomic committed file");
   assert.equal(fs.statSync(path.join(cwd,"session.lock")).size,0);
   assert.ok(!fs.existsSync(path.join(cwd,"another.lock")),id+" second lock unexpectedly created");
   assert.deepEqual(fs.readdirSync(cwd).filter(x=>x.includes(".nod3tmp.")),[]);
  };
  evaluate(auto,"auto_heavy",0,golden);
  evaluate(manual,"manual_heavy",2,null);
  const small=path.join(dir,"small.n3");
  fs.writeFileSync(small,fs.readFileSync(src,"utf8").replace("88000","12000").replace("4194304","30000000"));
  for(const [mode,id] of [["--ir59-native-auto-gc","auto_small"],["--ir43-native-tagged","manual_small"]]){
   const exe=path.join(dir,id+".exe");
   r=run(cc,[mode,small,exe],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   evaluate(exe,id,0,golden);
  }
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,small,c],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,22000);
   assert.equal(r.status,0,id+" C11 build "+r.stdout+"\n"+r.stderr);
   evaluate(exe,id,0,golden);
  }
  assert.equal(sha(cc),current);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B4-atomic-lock-gc-v1",allocations:88000,
   auto_exit:0,manual_exit:2,transitive_maps_survive:true,atomic_disk_bytes_exact:true,
   lock_lifetime:true,dual_general_C11_reduced:true,
   compiler_sha256:current,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ATOMIC_LOCK_R2B4_AUTO_GC_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR71 native atomic+lock maps survived 88k GC, dual C11, old GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:180});}
});