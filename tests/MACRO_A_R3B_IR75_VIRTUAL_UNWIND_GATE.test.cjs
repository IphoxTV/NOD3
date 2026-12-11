"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=27000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("IR75 real RtlLookupFunctionEntry and RtlVirtualUnwind reconstruct caller after dynamic operand-stack adjustment",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},d=path.join(build,"macro_a_r3b_ir75_virtual_unwind");
 fs.mkdirSync(d,{recursive:true});
 try{
  const boot=path.join(d,"boot.cmd"),probe=path.join(d,"probe.exe");
  const sourceProbe=path.join(root,"tests","fixtures","ir75_virtual_unwind_probe.c");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+sourceProbe+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,24000);
  assert.equal(r.status,0,"native Windows probe compilation "+r.stdout+"\n"+r.stderr);
  const src=path.join(d,"main.n3"),out=path.join(d,"main.exe");
  fs.writeFileSync(src,'fn main()->int { let x: int=3; let y: int=7; let z: int=x+y; print("UNWIND"); return z; }\n');
  r=run(cc,["--ir75-native-unwind",src,out],d);
  assert.equal(r.status,0,"IR75 EXE generation "+r.stdout+"\n"+r.stderr);
  r=run(probe,[out],d,13000);
  assert.equal(r.status,0,"RtlVirtualUnwind actual Windows API "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  assert.match(r.stdout,/unwind PASS/);
  r=run(out,[],d);
  assert.equal(r.status,10,"generated EXE behavior "+r.stdout+"\n"+r.stderr);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),"UNWIND\n");
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3B-IR75-RtlVirtualUnwind-v1",
   real_windows_RtlLookupFunctionEntry:true,real_windows_RtlVirtualUnwind:true,
   recovered_caller_RIP:true,recovered_caller_RSP:true,recovered_five_nonvolatiles:true,
   machine_stack_has_dynamic_temporary_values:true,runtime_exit:10,
   profile:"single nongraph function <=240 bytes, no runtime helper blobs",
   real_exception_unwind_certified:false,production_unwind_certified:false,
   gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3B_IR75_VIRTUAL_UNWIND_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] IR75 RtlLookupFunctionEntry + RtlVirtualUnwind restored caller RIP, RSP, RBX, RDI, R12, RBP, R13");
 }finally{fs.rmSync(d,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});