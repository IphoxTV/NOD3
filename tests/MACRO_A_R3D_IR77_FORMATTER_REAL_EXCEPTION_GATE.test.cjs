"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const input=path.join(root,"examples","general_ir","ir77_formatter_unwind.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(e,args,cwd,t=22000)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3D IR77 genuine formatter Windows INT3 in 3 MSVC COFF functions plus one CHAININFO region, RtlVirtualUnwind and resume",()=>{
 assert.ok(vc);
 const frozen={cc:hash(cc),gp:hash(gp),zip:hash(zip)},dir=path.join(build,"macro_a_r3d_ir77_real_exception");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const c=path.join(root,"tests","fixtures","ir77_formatter_real_exception_probe.c"),
   bat=path.join(dir,"compile.cmd"),probe=path.join(dir,"probe.exe");
  fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bat],root,18000);
  assert.equal(r.status,0,"Windows harness build "+r.stdout+"\n"+r.stderr);
  const exe=path.join(dir,"formatter.exe");
  r=run(cc,["--ir76-native-aslr-unwind",input,exe],dir);
  assert.equal(r.status,0,"IR77 emitter "+r.stdout+"\n"+r.stderr);
  const execution=run(exe,[],dir);
  assert.equal(execution.status,0,"formatter PE runtime "+execution.stdout+"\n"+execution.stderr);
  const actual=run(probe,[exe],dir,14000);
  assert.equal(actual.status,0,"Windows INT3 nested formatter "+actual.stdout+"\n"+actual.stderr+" signal "+actual.signal);
  assert.match(actual.stdout,/IR77 formatter real Windows unwind PASS 4\/4 incl chained record/);
  assert.equal(hash(cc),frozen.cc);assert.equal(hash(gp),frozen.gp);assert.equal(hash(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR77_FORMATTER_REAL_EXCEPTION_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3D-IR77-MSVC-COFF-formatter-real-unwind-v1",
   runtime_correct:true,real_Windows_INT3:4,
   function_names:["n63_decimal15_exact","n63_vs_pow10","n63_mul64"],
   nested_RtlVirtualUnwind_recovered_caller:true,
   text_matches_frozen_formatter_blob:true,
   all_COFF_exception_sites_certified:false,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR77 3 real INT3 in main formatter + two nested numerical helpers; unwind/RIP and correct decimal outputs");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});