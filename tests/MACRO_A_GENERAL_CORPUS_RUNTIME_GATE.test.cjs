"use strict";
/* Full differential integration of the 10 public General examples.
 * Each program is compiled through --general-auto and --general-legacy.
 * Every executable has its OWN runtime working directory; paths and file
 * side effects are compared without touching any pre-existing user data.
 * Unlike compile-only coverage, this qualifies observed runtime semantics.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
      zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=t=>t.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=10000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",
 windowsHide:true,timeout,maxBuffer:2000000});
const cases=["cli_summary","evaluation_order","graph_bridge","graph_gc_bridge",
 "hybrid_program","log_audit","mod_main","records",
 "recursive_and_collection","text_report"];
function fixture(name,cwd){
 fs.mkdirSync(cwd,{recursive:true});
 if(name==="cli_summary"){
  fs.writeFileSync(path.join(cwd,"summary.txt"),"alpha\nbeta\n");
  return ["summary.txt"];
 }
 if(name==="log_audit"){
  fs.writeFileSync(path.join(cwd,"events.txt"),"INFO ready\nWARN delayed\nERROR fail\n");
  return ["events.txt","audit.txt"];
 }
 if(name==="text_report"){
  fs.writeFileSync(path.join(cwd,"sample.txt"),"RED green red blue red blue");
 }
 return [];
}
function files(dir){
 const result=[];
 for(const filename of fs.readdirSync(dir).sort()){
  const full=path.join(dir,filename),st=fs.statSync(full);
  assert.ok(st.isFile(),"unexpected directory in isolated runtime");
  result.push({name:filename,bytes:st.size,sha256:sha(full)});
 }
 return result;
}
test("N3TIR41: runtime equivalence and side-effect parity for all ten historical General examples",()=>{
 assert.ok(vc,"MSVC x64 required");
 const shaGp36=sha(gp36),shaZip=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_general_runtime_gate");
 const corpus=path.join(work,"corpus");
 fs.mkdirSync(work,{recursive:true});
 try{
  fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const cmds=["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42"];
  const compiled=[];
  for(const name of cases){
   const source=path.join(corpus,name+".n3");
   const autoC=path.join(work,name+"_auto.c"),legacyC=path.join(work,name+"_legacy.c");
   let r=run(compiler,["--general-auto",source,autoC],work);
   assert.equal(r.status,0,"auto compile "+name+" "+r.stderr);
   assert.match(r.stderr,/backend=shared-ir/,"IR not selected for "+name);
   r=run(compiler,["--general-legacy",source,legacyC],work);
   assert.equal(r.status,0,"legacy compile "+name+" "+r.stderr);
   const exeAuto=path.join(work,name+"_auto.exe"),
         exeLegacy=path.join(work,name+"_legacy.exe");
   const cl=(c,e)=>'cl /nologo /Od /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
       path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
   cmds.push(cl(autoC,exeAuto),"if errorlevel 1 exit /b 1",
             cl(legacyC,exeLegacy),"if errorlevel 1 exit /b 2");
   compiled.push({name,exeAuto,exeLegacy});
  }
  cmds.push("exit /b 0");
  const batch=path.join(work,"compile_all.cmd");
  fs.writeFileSync(batch,cmds.join("\r\n")+"\r\n");
  const compile=run("cmd.exe",["/d","/c",batch],work,35000);
  assert.equal(compile.status,0,"MSVC all corpus "+compile.stdout+"\n"+compile.stderr);
  const results=[];
  for(const {name,exeAuto,exeLegacy} of compiled){
   const dirAuto=path.join(work,name+"_run_auto"),
         dirLegacy=path.join(work,name+"_run_legacy");
   const argsA=fixture(name,dirAuto),argsB=fixture(name,dirLegacy);
   assert.deepEqual(argsA,argsB);
   const a=run(exeAuto,argsA,dirAuto,10000),
         b=run(exeLegacy,argsB,dirLegacy,10000);
   assert.equal(a.status,0,name+" tagged failed "+a.stderr);
   assert.equal(b.status,0,name+" legacy failed "+b.stderr);
   assert.equal(norm(a.stdout),norm(b.stdout),name+" stdout mismatch");
   assert.deepEqual(files(dirAuto),files(dirLegacy),name+" file effects differ");
   results.push({
    name,stdout_sha256:crypto.createHash("sha256").update(norm(a.stdout)).digest("hex"),
    file_effects:files(dirAuto),exit_code:0,output_parity:true,
    file_parity:true
   });
  }
  assert.equal(sha(gp36),shaGp36);
  assert.equal(sha(zip),shaZip);
  const receipt={
   status:"PASS",corpus_examples:cases.length,executables_compiled:20,
   executables_executed:20,selected_backend:"shared-ir for all ten",
   runtime_parity_all:true,file_side_effect_parity_all:true,
   results,compiler_sha256:sha(compiler),
   frozen_gp36_sha256:shaGp36,frozen_gp36_zip_sha256:shaZip,
   no_original_examples_modified:true,complete_General_parity:false
  };
  fs.writeFileSync(path.join(build,"MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] historical General corpus 10/10: 20 C11 executables, "+
    "stdout/exit status/file side effects equal, GP36 immutable");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:140});
 }
});
