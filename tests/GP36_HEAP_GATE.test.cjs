"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict"),
fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),out=path.join(root,"build_general","gp36_heap");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=18000,input=null)=>cp.spawnSync(bin,args,{cwd,windowsHide:true,
 encoding:"utf8",timeout,maxBuffer:220000,...(input===null?{}:{input})});
const source=[
'fn change(s:str)->str{return s+"!";}',
'fn load()->str{return read_text("item.txt");}',
'fn pair(a:str,b:str)->str{return a+b;}',
'fn main()->int{',
' write_text("item.txt","old");',
' var remembered:str=load();',
' write_text("item.txt","new");',
' var fresh:str=load();',
' print(remembered);',
' print(fresh);',
' var initial:str="seed";',
' var snapshot:str=change(initial);',
' var grown:str=snapshot;',
' var i:int=0;',
' while(i<150){grown=change(grown);i=i+1;}',
' print(initial);',
' print(snapshot);',
' print(len(grown));',
' var second:str=pair(">",snapshot);',
' print(second);',
' if(remembered=="old"){print(1);}else{print(0);}',
' if(grown!=snapshot){print(1);}else{print(0);}',
' return 0;}'
].join("\n")+"\n";
test("GP36 integrated native heap: MSVC /W4 /WX build, immutable strings across repeated callsites, fn str args/return, disk IO, exact GP35 legacy",()=>{
 assert.ok(vc,"MSVC x64 unavailable");fs.mkdirSync(out,{recursive:true});
 const bat=path.join(out,"gp36_bootstrap.cmd");
 fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 6",
  'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_GP36_WINDOWS.bat")+'"',
  "exit /b %errorlevel%"].join("\r\n")+"\r\n");
 const build=run("cmd.exe",["/d","/c",bat],root,35000);
 assert.equal(build.status,0,"GP36 strict compiler build failed:\n"+build.stdout+"\n"+build.stderr);
 const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 oldGP35Current=path.join(root,"build_general","gp35_ir","nod3c_gp35.exe"),
 gp35=fs.existsSync(oldGP35Current)?oldGP35Current:
 path.resolve(root,"..","_NOD3_ARCHIVE","NOD3_GP35_RETIRED_GP36_20261117",
 "build_general","gp35_ir","nod3c_gp35.exe");
 assert.ok(fs.statSync(gp36).size>100000);
 const work=fs.mkdtempSync(path.join(out,"gp36_accept_"));
 try{
  const n3=path.join(work,"heap.n3"),exe=path.join(work,"heap.exe"),
   prior=path.join(work,"prior.exe"),compat=path.join(work,"compat.exe");
  fs.writeFileSync(n3,source);
  const result=run(gp36,["--ir36-native",n3,exe],work);
  assert.equal(result.status,0,"Native GP36 compilation: "+result.stdout+"\n"+result.stderr);
  const emitted=run(gp36,["--ir36-json",n3],work);
  assert.equal(emitted.status,0,"GP36 shared typed IR: "+emitted.stderr);
  const irdata=JSON.parse(emitted.stdout);
  assert.ok(irdata.functions.some(f=>f.instructions.some(op=>op.op==="concat-text")));
  const program=run(exe,[],work);
  const expected="old\nnew\nseed\nseed!\n155\n>seed!\n1\n1\n";
  assert.equal(program.status,0,"GP36 native process exit "+program.status+" stderr "+program.stderr);
  assert.equal(program.stdout.replace(/\r\n/g,"\n"),expected,
   "GP36 native heap strings did not preserve previous data");
  assert.deepEqual(fs.readFileSync(path.join(work,"item.txt")),Buffer.from("new"));
  const budgetSource=path.join(work,"budget.n3"),budgetExe=path.join(work,"budget.exe");
  fs.writeFileSync(budgetSource,[
   'fn extend(x:str)->str{return x+".";}', 'fn main()->int{',
   ' var s:str="X";var i:int=0;',
   ' while(i<12000){s=extend(s);i=i+1;}',
   ' print(len(s));return 0;}'
  ].join("\n")+"\n");
  const budgetCompiled=run(gp36,["--ir36-native",budgetSource,budgetExe],work);
  assert.equal(budgetCompiled.status,0,"Budget source compile: "+budgetCompiled.stderr);
  const budgetProcess=run(budgetExe,[],work,16000);
  assert.equal(budgetProcess.status,2,
    "GP36 must fail closed on 64 MiB process heap budget, exit "+budgetProcess.status);
  const oldSrc=path.join(root,"examples","gp35_native","notes.n3");
  for(const [compiler,output] of [[gp35,prior],[gp36,compat]]){
   const r=run(compiler,["--ir35-native",oldSrc,output],work);
   assert.equal(r.status,0,"GP35 compat codegen "+r.stderr);
  }
  assert.equal(sha(prior),sha(compat),"GP35 generated target was altered");
  const receipt={status:"PASS",compiler_sha256:sha(gp36),native_exe_bytes:fs.statSync(exe).size,
   heap_process_exit:program.status,exact_stdout:program.stdout.replace(/\r\n/g,"\n"),
   many_dynamic_evaluations:150,budget_exhaustion_exit:2,old_references_unchanged:true,returned_string_across_functions:true,
   repeated_read_callsite_independent:true,shared_IR_json:true,
   gp35_legacy_PE_sha256:sha(prior),legacy_byte_identical:true};
  fs.writeFileSync(path.join(root,"build_general","gp36_ir","GP36_HEAP_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] GP36 heap str immutable across repeated read/concat in loop, fn str args/return, file IO; GP35 old PE byte-identical");
  console.log(JSON.stringify({compiler_bytes:fs.statSync(gp36).size,exe_bytes:receipt.native_exe_bytes,stdout:expected}));
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:12,retryDelay:130})}
});
