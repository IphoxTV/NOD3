"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=25000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:900000});
test("IR75 Windows real exceptions in graph eval and seek thunk: RtlVirtualUnwind to caller and resume",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3b_ir75_real_graph_exception");
 fs.mkdirSync(work,{recursive:true});
 try{
  const probe=path.join(work,"probe.exe"),boot=path.join(work,"probe.cmd");
  const c=path.join(root,"tests","fixtures","ir75_real_graph_exception_probe.c");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,23000);
  assert.equal(r.status,0,"graph exception harness build "+r.stdout+"\n"+r.stderr);
  const corpus=path.join(work,"corpus");fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const source=path.join(corpus,"ir75_graph_assert.n3"),exe=path.join(work,"graph_unwind.exe");
  fs.writeFileSync(source,'graph "graphs/parabola.n3" as parabola;\n'+
    'fn main()->int { let original:map=parabola(2); let optimal:map=parabola_seek(0); '+
    'assert(get(original,"y")==16); assert(get(optimal,"y")==25); return 0; }\n');
  r=run(cc,["--ir75-native-unwind",source,exe],work);
  assert.equal(r.status,0,"IR75 graph PE compile "+r.stdout+"\n"+r.stderr);
  r=run(exe,[],work,16000);
  assert.equal(r.status,0,"IR75 graph and seek runtime "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  const result=run(probe,[exe],work,15000);
  assert.equal(result.status,0,"real Windows graph breakpoint "+result.stdout+"\n"+result.stderr+" signal "+result.signal);
  assert.match(result.stdout,/graph-real-unwind PASS thunks=2/);
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3B-IR75-real-graph-breakpoint-v1",
   actual_breakpoints_in_both_graph_thunks:2,actual_WINDOWS_VEH:true,
   actual_RtlVirtualUnwind_with_real_CONTEXT:true,restored_RIP_RSP_RBX_RDI_R12_R13_and_RBP:true,
   resumed_to_host_caller_after_exception:true,
   graph_and_seek_runtime_correct:true,
   exception_in_middle_of_numeric_eval_not_yet_tested:true,
   complete_helper_unwind_not_yet_certified:true,compiler_sha256:sha(cc),gp36_sha256:frozen.gp,
   gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3B_IR75_REAL_GRAPH_EXCEPTION_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] two real Win64 breakpoint exceptions in graph evaluation/seek thunks recovered caller via RtlVirtualUnwind");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:180});}
});