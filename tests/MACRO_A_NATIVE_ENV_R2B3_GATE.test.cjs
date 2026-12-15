"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","native_env_integration.n3"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const env={...process.env,NOD3_R2B3_VISIBLE:"alpha beta",NOD3_R2B3_EMPTY:""};
delete env.NOD3_R2B3_MISSING;
const run=(ex,args,cwd,t=23000,override)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000,env:override||process.env});
test("N3TIR68 native env: dynamic names, present/missing/empty, 2 General C11, conditional IAT",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b3_env");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native compile "+r.stdout+"\n"+r.stderr);
  const expected="alpha beta\nstr\n0\ntrue\ntrue\nalpha beta\n";
  const execute=(exe,name)=>{
   const rr=run(exe,[],dir,18000,env);
   assert.equal(rr.status,0,name+" exit "+rr.status+" "+rr.stdout+"\n"+rr.stderr+" signal="+rr.signal);
   assert.equal(norm(rr.stdout),expected,name+" stdout");
  };
  execute(native,"native");
  const pe=fs.readFileSync(native);
  for(const imp of ["GetEnvironmentVariableA","GetLastError"])assert.ok(pe.includes(Buffer.from(imp+"\0","ascii")),imp+" absent");
  assert.ok(!pe.includes(Buffer.from("GetCommandLineA\0","ascii")),"args-only import leaked");
  for(const [mode,name]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,name+".c"),exe=path.join(dir,name+".exe"),bat=path.join(dir,name+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,name+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root);
   assert.equal(r.status,0,name+" C11 compile "+r.stdout+"\n"+r.stderr);
   execute(exe,name);
  }
  const historical=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"history "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")));
  assert.equal(sha(cc),compilerHash);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B3-native-env-v1",dual_C11_parity:true,
   empty_is_string:true,missing_is_nil:true,dynamic_name:true,conditional_K32_imports:true,
   gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,compiler_sha256:compilerHash,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ENV_R2B3_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR68 env() native: dynamic, empty, absent, 2 C11, KERNEL32-only imports, historical GP36");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});