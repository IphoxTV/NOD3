"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=25000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3B IR75 native graph/thunk runtime and Windows RtlVirtualUnwind compared to stable PE",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3b_ir75_graph");
 fs.mkdirSync(work,{recursive:true});
 try{
  const probe=path.join(work,"probe.exe"),boot=path.join(work,"probe.cmd");
  const c=path.join(root,"tests","fixtures","ir75_virtual_unwind_probe.c");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,24000);
  assert.equal(r.status,0,"probe build "+r.stdout+"\n"+r.stderr);
  const compilerBoot=path.join(work,"compile_nod3.cmd");
  fs.writeFileSync(compilerBoot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",compilerBoot],root,30000);
  assert.equal(r.status,0,"NOD3 compiler rebuild "+r.stdout+"\n"+r.stderr);
  const corpus=path.join(work,"corpus");
  fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const src=path.join(corpus,"ir75_graph_assert.n3"),stable=path.join(work,"stable.exe"),unwound=path.join(work,"unwind.exe");
  fs.writeFileSync(src,'graph "graphs/parabola.n3" as parabola;\n'+
    'fn main()->int { let original:map=parabola(2); let optimal:map=parabola_seek(0); '+
    'assert(get(original,"y")==16); assert(get(optimal,"y")==25); return 0; }\n');
  for(const [mode,out]of [["--ir43-native-tagged",stable],["--ir75-native-unwind",unwound]]){
   r=run(cc,[mode,src,out],work);
   assert.equal(r.status,0,"graph compile "+mode+" "+r.stdout+"\n"+r.stderr);
  }
  const outcomes=[];
  for(const [name,exe]of [["stable",stable],["unwind",unwound]]){
   const cwd=path.join(work,"run_"+name);fs.mkdirSync(cwd,{recursive:true});
   r=run(exe,[],cwd,18000);
   outcomes.push({name,exit:r.status,stdout:r.stdout.replace(/\r\n/g,"\n"),stderr:r.stderr,signal:r.signal});
   assert.equal(r.status,0,"runtime "+name+" "+r.stdout+"\n"+r.stderr);
   assert.deepEqual(fs.readdirSync(cwd),[],"unexpected file effects "+name);
  }
  assert.equal(outcomes[0].stdout,outcomes[1].stdout);
  const b=fs.readFileSync(unwound),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20;
  const pdataSize=b.readUInt32LE(op+116+3*8);
  assert.equal(pdataSize,36,"expected one General + eval & seek graph thunks");
  r=run(probe,[unwound],work,15000);
  assert.equal(r.status,0,"graph RtlVirtualUnwind "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  assert.match(r.stdout,/unwind PASS functions=3/);
  assert.match(r.stdout,/type=graph/);
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3B-IR75-graph-thunks-v1",
   original_graph_source_unchanged:true,stable_and_unwind_runtime_equal:true,
   exception_entries:3,windows_RtlVirtualUnwind_all_entries:true,
   no_real_fault_test:true,internal_eval_unwind_not_qualified:true,
   outcomes,compiler_sha256:sha(cc),gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3B_IR75_GRAPH_UNWIND_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] IR75 graph evaluate+seek, same runtime output as tagged; Windows RtlVirtualUnwind recovers graph frames");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});