"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R2.D native graph /? and ?: safe divide and fallback exact against both fresh C11",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const folder=path.join(root,"examples","general"),files=["native_graph_safe_div.n3","graphs/native_r2d_safe_div.n3"];
 const hashes=files.map(n=>({name:n,hash:sha(path.join(folder,n))}));
 const dir=path.join(build,"macro_a_r2d_graph_safe_div");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const corpus=path.join(dir,"corpus");fs.cpSync(folder,corpus,{recursive:true});
  const source=path.join(corpus,"native_graph_safe_div.n3"),native=path.join(dir,"native.exe");
  let r=run(cc,["--ir43-native-tagged",source,native],dir);
  assert.equal(r.status,0,"PE compile "+r.stdout+"\n"+r.stderr);
  const exec=(file,kind)=>{
   const cwd=path.join(dir,"run_"+kind);fs.mkdirSync(cwd,{recursive:true});
   const rr=run(file,[],cwd,18000);
   assert.equal(rr.status,0,kind+" exit "+rr.status+" "+rr.stdout+"\n"+rr.stderr+" "+rr.signal);
   assert.deepEqual(fs.readdirSync(cwd),[],kind+" unexpectedly wrote files");
   return norm(rr.stdout);
  };
  const expected=exec(native,"native");
  for(const [mode,name] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,name+".c"),exe=path.join(dir,name+".exe"),bat=path.join(dir,name+".cmd");
   r=run(cc,[mode,source,c],dir);assert.equal(r.status,0,name+" emit "+r.stdout+"\n"+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,21000);assert.equal(r.status,0,name+" build "+r.stdout+"\n"+r.stderr);
   assert.equal(exec(exe,name),expected,name+" output mismatch");
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  assert.deepEqual(files.map(n=>({name:n,hash:sha(path.join(folder,n))})),hashes);
  const receipt={status:"PASS",schema:"NOD3-R2D-safe-div-fallback-v1",cases:["zero denominator","sub-epsilon denominator","epsilon boundary","finite division","signed division"],native_vs_2_C11:true,stdout:expected,sha256_stdout:crypto.createHash("sha256").update(expected).digest("hex"),compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,sources:hashes};
  fs.writeFileSync(path.join(build,"MACRO_A_R2D_GRAPH_SAFE_DIV_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] graph /? and ?: exact native PE vs dual C11\n"+expected);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});