"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_auto_gc_str_decimal_roots.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(e,a,c,t=22000)=>cp.spawnSync(e,a,{cwd:c,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:800000});
const norm=s=>s.replace(/\r\n/g,"\n");
const golden="1.4142135623731\n1e+308\n-0\n0.333333333333333\n1.4142135623731|1e+308|-0|0.333333333333333\ntrue\n";
test("R2.A3 decimal str roots across 88k auto GC allocations and dual C11 reduced parity",()=>{
 assert.ok(vc);
 const baseline={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a3_str_gc");fs.mkdirSync(dir,{recursive:true});
 try{
  const auto=path.join(dir,"auto.exe"),old=path.join(dir,"old.exe");
  let r=run(cc,["--ir59-native-auto-gc",src,auto],dir);
  assert.equal(r.status,0,"auto compiler "+r.stderr);
  r=run(auto,[],dir);
  assert.equal(r.status,0,"auto run "+r.stderr+" "+r.signal);
  assert.equal(norm(r.stdout),golden);
  r=run(cc,["--ir43-native-tagged",src,old],dir);
  assert.equal(r.status,0,"old compiler "+r.stderr);
  r=run(old,[],dir);
  assert.equal(r.status,2,"manual collector must exhaust heap");
  const small=path.join(dir,"small.n3");
  fs.writeFileSync(small,fs.readFileSync(src,"utf8")
    .replace("88000","12000").replace("3000000","30000000"));
  for(const [mode,stem]of [["--ir59-native-auto-gc","auto_small"],["--ir43-native-tagged","old_small"]]){
   const target=path.join(dir,stem+".exe");
   r=run(cc,[mode,small,target],dir);
   assert.equal(r.status,0,mode+" reduced compile "+r.stderr);
   r=run(target,[],dir);
   assert.equal(r.status,0,mode+" reduced run "+r.stderr);
   assert.equal(norm(r.stdout),golden);
  }
  for(const [mode,stem]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
   r=run(cc,[mode,small,c],dir);
   assert.equal(r.status,0,mode+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
    cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root);
   assert.equal(r.status,0,stem+" C11 compiler "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],dir);
   assert.equal(r.status,0,stem+" C11 run "+r.stderr);
   assert.equal(norm(r.stdout),golden);
  }
  assert.equal(sha(cc),baseline.cc);assert.equal(sha(gp),baseline.gp);assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2A3-native-str-auto-gc-v1",
   allocations:88000,native_auto_exit:0,manual_exit:2,reduced_dual_c11:true,
   source_sha256:sha(src),compiler_sha256:baseline.cc,
   gp36_sha256:baseline.gp,zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_STR_R2A3_AUTO_GC_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] numeric str() strings survive 88k auto-GC allocations; 2 General oracles agree");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});