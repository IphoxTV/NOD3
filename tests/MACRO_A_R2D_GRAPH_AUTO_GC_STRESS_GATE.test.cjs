"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const source=path.join(root,"examples","general","native_graph_auto_gc_stress.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(e,args,cwd,t=21000)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R2.D graph results survive 88k allocations with native autoGC and dual General C11 reduced oracle",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip),src:sha(source)},dir=path.join(build,"macro_a_r2d_graph_gc_stress");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const corpus=path.join(dir,"corpus");fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const original=path.join(corpus,"native_graph_auto_gc_stress.n3");
  const expected="roots 16 25 true true\nafter 25 true\ntrue\n";
  const runApp=(exe,who,exit,output)=>{
   const cwd=path.join(dir,"run_"+who);fs.mkdirSync(cwd,{recursive:true});
   const r=run(exe,[],cwd,18000);
   assert.equal(r.status,exit,who+" exit "+r.status+" signal "+r.signal+" "+r.stdout+"\n"+r.stderr);
   if(output!==null)assert.equal(norm(r.stdout),output,who+" stdout");
   assert.deepEqual(fs.readdirSync(cwd),[],who+" unexpectedly touched filesystem");
  };
  const heavy=path.join(dir,"heavy_gc.exe"),manual=path.join(dir,"heavy_manual.exe");
  for(const [mode,exe] of [["--ir59-native-auto-gc",heavy],["--ir43-native-tagged",manual]]){
   const r=run(cc,[mode,original,exe],dir,10000);
   assert.equal(r.status,0,mode+" compile "+r.stdout+"\n"+r.stderr);
  }
  runApp(heavy,"auto_heavy",0,expected);
  runApp(manual,"manual_heavy",2,null);
  const reduced=path.join(corpus,"reduced_graph.n3");
  fs.writeFileSync(reduced,fs.readFileSync(original,"utf8").replace("88000","12000").replace("4194304","30000000"));
  for(const [mode,who] of [["--ir59-native-auto-gc","auto_small"],["--ir43-native-tagged","manual_small"]]){
   const exe=path.join(dir,who+".exe");
   const r=run(cc,[mode,reduced,exe],dir);
   assert.equal(r.status,0,who+" emit "+r.stderr);
   runApp(exe,who,0,expected);
  }
  for(const [mode,who]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,who+".c"),exe=path.join(dir,who+".exe"),bat=path.join(dir,who+".cmd");
   let r=run(cc,[mode,reduced,c],dir);
   assert.equal(r.status,0,who+" emit "+r.stdout+"\n"+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,24000);assert.equal(r.status,0,who+" C11 build "+r.stdout+"\n"+r.stderr);
   runApp(exe,who,0,expected);
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);assert.equal(sha(source),frozen.src);
  fs.writeFileSync(path.join(build,"MACRO_A_R2D_GRAPH_AUTO_GC_STRESS_GATE.json"),JSON.stringify({
   status:"PASS",schema:"NOD3-R2D-graph-auto-gc-v1",allocations:88000,auto_exit:0,manual_exit:2,
   graph_result_maps_retained:true,graph_reusable_after_gc:true,dual_C11_reduced_parity:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,source_sha256:frozen.src
  },null,2)+"\n");
  console.log("[PASS] R2D graph maps retained across 88000 native autoGC allocations; C11 parity reduced; manual heavy OOM");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});