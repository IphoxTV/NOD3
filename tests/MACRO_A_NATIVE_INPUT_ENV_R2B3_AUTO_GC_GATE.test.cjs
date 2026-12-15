"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","native_input_environment_auto_gc.n3"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const env={...process.env,NOD3_R2B3_E2E:"env-123"},args=["alpha beta","gamma"],input="12345";
const golden="2\nalpha beta\nenv-123\ntrue\n12345\ntrue\n";
const run=(ex,av,cwd,t=24000)=>cp.spawnSync(ex,av,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000,env,input});
test("N3TIR69 all four R2.B3 primitives together: auto-GC 88k, two General C11, conditional IAT",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b3_integrated");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc),auto=path.join(dir,"auto.exe"),manual=path.join(dir,"manual.exe");
  for(const [mode,exe]of [["--ir59-native-auto-gc",auto],["--ir43-native-tagged",manual]]){
   r=run(cc,[mode,src,exe],dir);
   assert.equal(r.status,0,mode+" compile "+r.stdout+"\n"+r.stderr);
  }
  r=run(auto,args,dir);
  assert.equal(r.status,0,"auto GC "+r.stdout+"\n"+r.stderr+" signal="+r.signal);
  assert.equal(norm(r.stdout),golden,"auto output");
  r=run(manual,args,dir);
  assert.equal(r.status,2,"manual expected monotonic heap exhaustion");
  const pe=fs.readFileSync(auto);
  for(const symbol of ["GetLastError","GetEnvironmentVariableA","GetCommandLineA"]){
   assert.ok(pe.includes(Buffer.from(symbol+"\0","ascii")),"required import missing: "+symbol);
  }
  const reduced=path.join(dir,"small.n3");
  fs.writeFileSync(reduced,fs.readFileSync(src,"utf8").replace("88000","12000").replace("4194304","30000000"));
  for(const [mode,stem]of [["--ir59-native-auto-gc","small_auto"],["--ir43-native-tagged","small_manual"]]){
   const exe=path.join(dir,stem+".exe");
   r=run(cc,[mode,reduced,exe],dir);
   assert.equal(r.status,0,stem+" emit "+r.stderr);
   r=run(exe,args,dir);
   assert.equal(r.status,0,stem+" run "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),golden,stem+" output");
  }
  for(const [mode,stem]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
   r=run(cc,[mode,reduced,c],dir);
   assert.equal(r.status,0,stem+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,22000);
   assert.equal(r.status,0,stem+" C11 build "+r.stdout+"\n"+r.stderr);
   r=run(exe,args,dir);
   assert.equal(r.status,0,stem+" C11 runtime "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),golden,stem+" C11 output");
  }
  assert.equal(sha(cc),compilerHash);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B3-native-input-env-gc-v1",
   functions:["args","env","read_stdin","try_parse_int"],allocations:88000,
   auto_exit:0,manual_exit:2,reduced_dual_C11_parity:true,
   commandline_quotes:true,stdin_pipe:true,environment_inherited:true,
   conditional_K32_imports:true,compiler_sha256:compilerHash,gp36_sha256:frozen.gp,
   zip_sha256:frozen.zip,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_INPUT_ENV_R2B3_AUTO_GC_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR69 4 native R2.B3 builtins combined under 88k GC, 2 C11 reduced, GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});