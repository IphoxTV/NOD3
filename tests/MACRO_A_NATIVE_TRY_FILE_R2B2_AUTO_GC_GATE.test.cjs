"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_try_file_auto_gc_maps.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=22000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
const golden="false\nnot_found\ntrue\ntrue\n10\ntrue\ntrue\nCaffè🙂\ntrue\ntrue\n";
test("N3TIR65 fallible maps in nested list survive 88k auto-GC allocations; dual General parity",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b2_try_gc");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"boot "+r.stdout+"\n"+r.stderr);
  const compiler=sha(cc);
  const auto=path.join(dir,"auto.exe"),manual=path.join(dir,"manual.exe");
  for(const [mode,exe]of [["--ir59-native-auto-gc",auto],["--ir43-native-tagged",manual]]){
   r=run(cc,[mode,src,exe],dir);
   assert.equal(r.status,0,mode+" compile "+r.stdout+"\n"+r.stderr);
  }
  const runCase=(exe,stem,expectedExit,output)=>{
   const cwd=path.join(dir,stem);fs.mkdirSync(cwd,{recursive:true});
   const result=run(exe,[],cwd,19500);
   assert.equal(result.status,expectedExit,stem+" exit "+result.stdout+"\n"+result.stderr+" "+result.signal);
   if(output!==null)assert.equal(norm(result.stdout),output,stem+" output");
   assert.equal(fs.readFileSync(path.join(cwd,"persist.txt"),"utf8"),"Caffè🙂",stem+" file bytes");
  };
  runCase(auto,"auto_heavy",0,golden);
  runCase(manual,"manual_heavy",2,null);
  const reduced=path.join(dir,"reduced.n3");
  fs.writeFileSync(reduced,fs.readFileSync(src,"utf8").replace("88000","12000").replace("3000000","30000000"));
  for(const [mode,stem]of [["--ir59-native-auto-gc","auto_small"],["--ir43-native-tagged","manual_small"]]){
   const exe=path.join(dir,stem+".exe");
   r=run(cc,[mode,reduced,exe],dir);assert.equal(r.status,0,stem+" compile "+r.stderr);
   runCase(exe,stem,0,golden);
  }
  for(const [mode,stem]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
   r=run(cc,[mode,reduced,c],dir);assert.equal(r.status,0,stem+" emit "+r.stderr);
   const command='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",command,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,22000);
   assert.equal(r.status,0,stem+" oracle build "+r.stdout+"\n"+r.stderr);
   runCase(exe,stem,0,golden);
  }
  assert.equal(sha(cc),compiler);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B2-try-file-auto-gc-v1",
   allocations:88000,manual_oom_exit:2,auto_exit:0,dual_C11_reduced:true,
   transitive_map_list_roots:true,compiler_sha256:compiler,
   gp36_sha256:frozen.gp,zip_sha256:frozen.zip,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_TRY_FILE_R2B2_AUTO_GC_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR65 file error maps nested in lists survive 88k auto-GC allocations, dual C11 byte parity");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});