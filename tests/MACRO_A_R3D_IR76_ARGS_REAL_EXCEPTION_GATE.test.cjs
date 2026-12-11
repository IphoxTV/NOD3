"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","ir76_args_unwind.n3"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3D IR76 actual Windows exception in N69 args helper restores RBX/RDI using SAVE_NONVOL then continues parsing",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3d_n69_exception");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const c=path.join(root,"tests","fixtures","ir76_n69_real_exception_probe.c"),probe=path.join(dir,"probe.exe"),batch=path.join(dir,"probe.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",batch],root,24000);
  assert.equal(r.status,0,"native Win64 probe build "+r.stdout+"\n"+r.stderr);
  const exe=path.join(dir,"args_unwind.exe");
  r=run(cc,["--ir76-native-aslr-unwind",src,exe],dir);
  assert.equal(r.status,0,"NOD3 compiler "+r.stdout+"\n"+r.stderr);
  r=run(exe,["arg1","two words"],dir);
  assert.equal(r.status,2,"args program runtime "+r.stdout+"\n"+r.stderr);
  r=run(probe,[exe],dir,12000);
  assert.equal(r.status,0,"real Windows VEH+unwind "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  assert.match(r.stdout,/N69 args real unwind PASS 2\/2/);
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3D-IR76-N69-Windows-real-exception-v1",
   real_Windows_INT3_events:2,real_VEH_CONTEXT:true,real_RtlVirtualUnwind:true,
   restored_RIP_RSP_RBX_RDI_and_unchanged_nonvolatiles:true,
   parser_continues_and_outputs_verified:true,
   test_scope:"single stack-neutral N69 freestanding parser helper; formatter and GC not qualified",
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR76_ARGS_REAL_EXCEPTION_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R3D N69 args: 2 actual INT3 within helper, RtlVirtualUnwind recovered caller + RBX/RDI, parsing resumed");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});