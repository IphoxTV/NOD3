"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("IR76 actual breakpoint exception inside generated PE64 leaf, VEH uses real context + RtlVirtualUnwind then resumes",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3c_ir76_real_leaf_exception");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const c=path.join(root,"tests","fixtures","ir75_real_exception_probe.c"),bat=path.join(dir,"probe.cmd"),probe=path.join(dir,"probe.exe");
  fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bat],root,23000);
  assert.equal(r.status,0,"Win64 breakpoint probe build "+r.stdout+"\n"+r.stderr);
  const source=path.join(dir,"main.n3"),native=path.join(dir,"unwind.exe");
  fs.writeFileSync(source,'fn leaf()->int { let x:int=7; return x; }\nfn main()->int { return leaf(); }\n');
  r=run(cc,["--ir76-native-aslr-unwind",source,native],dir);
  assert.equal(r.status,0,"IR76 generated PE compile "+r.stdout+"\n"+r.stderr);
  r=run(native,[],dir,11000);
  assert.equal(r.status,7,"generated program output "+r.stdout+"\n"+r.stderr);
  const observed=run(probe,[native],dir,13000);
  assert.equal(observed.status,0,"real exception probe "+observed.stdout+"\n"+observed.stderr+" signal "+observed.signal);
  assert.match(observed.stdout,/real-breakpoint=1 unwind-valid=1 leaf-value=7\.0/);
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3C-IR76-real-Windows-breakpoint-v1",
   real_vectored_exception_handler:true,actual_breakpoint_inside_generated_PE:true,
   RtlVirtualUnwind_used_real_exception_context:true,
   caller_RIP_RSP_and_5_nonvolatile_registers_restored:true,
   execution_resumed_after_breakpoint:true,leaf_numeric_result:7,
   graph_real_exception_not_yet_tested:true,seh_unwind_with_exception_handlers_not_yet_tested:true,
   gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3C_IR76_REAL_LEAF_EXCEPTION_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] IR76 real Windows INT3 -> VEH -> RtlVirtualUnwind caller reconstruction -> resume, leaf returns 7");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});