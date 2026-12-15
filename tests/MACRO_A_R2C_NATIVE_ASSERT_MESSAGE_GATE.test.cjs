"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_assert_message_r2c.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(e,args,cwd,t=23000)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR72 assert false preserves user message on STDERR; successful any-message stays lazy",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2c_assert_message");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);assert.equal(r.status,0,"boot "+r.stdout+"\n"+r.stderr);
  const compiler=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);assert.equal(r.status,0,"native emit "+r.stderr);
  const check=(exe,who)=>{
   const rr=run(exe,[],dir);
   assert.equal(rr.status,2,who+" expected assert exit 2; got "+rr.status+" "+rr.stdout+"\n"+rr.stderr);
   assert.equal(norm(rr.stdout),"before-failure 7\n",who+" must not execute after failed assertion");
   assert.match(norm(rr.stderr),/\[NOD3 runtime\] R2C_ASSERT_MESSAGE_SENTINEL\n/,who+" diagnostic absent");
   return rr;
  };
  const nr=check(native,"native");
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,21000);assert.equal(r.status,0,id+" C11 build "+r.stdout+"\n"+r.stderr);
   const rr=check(exe,id);
   assert.equal(norm(nr.stderr),norm(rr.stderr).split("  at ")[0],id+" first diagnostic line differs");
  }
  const old=path.join(dir,"historic.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),old],dir);
  assert.equal(r.status,0,"historical emit "+r.stderr);
  assert.equal(sha(old),sha(path.join(build,"nod3_tagged_integrated_demo.exe")));
  assert.equal(sha(cc),compiler);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2C-assert-message-v1",
   user_diagnostic_stderr:true,lazy_any_arg_on_success:true,exit_2:true,
   dual_C11_diagnostic_first_line:true,dual_C11_stdout:true,
   historic_PE_identical:true,compiler_sha256:compiler,gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R2C_NATIVE_ASSERT_MESSAGE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR72 assert(message) false diagnostic, 2 C11 first line, lazy any, frozen GP36/PE");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});