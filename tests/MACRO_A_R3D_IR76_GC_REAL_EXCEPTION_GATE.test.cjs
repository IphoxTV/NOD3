"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","ir76_explicit_gc_unwind.n3"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3D actual Windows INT3 in GC helper before and after scratch RSP adjustment; unwind eight saved registers using stable RBP",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3d_gc_exception");
 fs.mkdirSync(work,{recursive:true});
 try{
  const script=path.join(work,"probe.cmd"),probe=path.join(work,"probe.exe"),c=path.join(root,"tests","fixtures","ir76_gc_real_exception_probe.c");
  fs.writeFileSync(script,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",script],root,24000);
  assert.equal(r.status,0,"Windows GC VEH probe compilation "+r.stdout+"\n"+r.stderr);
  const exe=path.join(work,"gc.exe");
  r=run(cc,["--ir76-native-aslr-unwind",src,exe],work);
  assert.equal(r.status,0,"IR76 GC PE compilation "+r.stdout+"\n"+r.stderr);
  r=run(exe,[],work,12000);
  assert.equal(r.status,0,"IR76 real GC runtime "+r.stdout+"\n"+r.stderr);
  r=run(probe,[exe],work,12000);
  assert.equal(r.status,0,"real Win64 GC exception and unwind "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  assert.match(r.stdout,/GC real Win64 unwind PASS 2\/2/);
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR76_GC_REAL_EXCEPTION_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3D-IR76-GC-real-Win64-exception-v1",
   real_INT3_events:2,GC_RBP_stable_before_and_after_scratch_allocation:true,
   actual_RtlVirtualUnwind_win64:true,restored_RIP_RSP_and_all_8_nonvolatile_registers:true,
   runtime_GC_completed_in_independent_execution:true,
   test_faults_only_at_body_entry_not_inside_heap_calls:true,
   all_GC_helper_paths_certified:false,full_SEH_certified:false,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR76 GC: real Windows INT3 x2 before/after RSP scratch, recovered caller and all 8 nonvolatiles");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:180});}
});