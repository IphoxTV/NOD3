"use strict";
/* One integrated acceptance gate for N3TIR38 dynamic General-only values.
 * Builds on the user's Windows PC without touching GP36 release artifacts.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const baseline=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(binary,args,cwd,t=20000)=>cp.spawnSync(binary,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000
});
const normalized=x=>x.replace(/\r\n/g,"\n");
const expected=[
 "true","false","nil","3","4","6","4","<list:4>","7",
 "true","map","12.25","3.75","nil","ok","4","nil-match","has-x",""
].join("\n");
test("N3TIR38 dynamic values and collection semantics: shared IR versus General, native fail-closed",()=>{
 assert.ok(vc,"MSVC x64 developer tools required");
 fs.mkdirSync(build,{recursive:true});
 const baselineSha=sha(baseline),releaseSha=sha(release);
 const work=path.join(build,"macro_a_dynamic_gate");
 fs.mkdirSync(work,{recursive:true});
 const source=path.join(work,"dynamic_values.n3");
 const cTagged=path.join(work,"tagged.c"),cGeneral=path.join(work,"general.c");
 const exeTagged=path.join(work,"tagged.exe"),exeGeneral=path.join(work,"general.exe");
 try{
  fs.copyFileSync(path.join(root,"examples","general_ir","dynamic_values.n3"),source);
  const buildCmd=path.join(work,"build_compiler.cmd");
  fs.writeFileSync(buildCmd,[
   "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 40",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",buildCmd],root,28000);
  assert.equal(r.status,0,"compiler bootstrap: "+r.stdout+"\n"+r.stderr);
  const version=run(compiler,["--version"],work);
  assert.equal(version.status,0);
  for(const [mode,output] of [
    ["--general-ir",cTagged],["--general",cGeneral]]){
   r=run(compiler,[mode,source,output],work);
   assert.equal(r.status,0,mode+" output: "+r.stderr);
  }
  const raw=run(compiler,["--ir36-ir",source],work);
  assert.equal(raw.status,0,"IR export: "+raw.stderr);
  const ir=JSON.parse(raw.stdout);
  assert.equal(ir.schema,"N3TIR38-v1");
  assert.equal(ir.semantics,"typed-dynamic-v1");
  assert.equal(ir.numeric.kind,"IEEE754-double");
  assert.equal(ir.memory.kind,"tracing-GC");
  assert.deepEqual(ir.supported_targets,["general-ir"]);
  const opstream=ir.functions.flatMap(f=>f.ops);
  const names=new Set(opstream.map(o=>o.op));
  for(const name of ["num-constant","nil-constant","builtin","print-dynamic",
                     "index-dynamic","binary-dynamic","bool-constant"])
   assert.ok(names.has(name),"dynamic opcode missing: "+name);
  const fn=ir.functions.find(x=>x.name==="main");
  assert.ok(fn.locals.some(v=>v.name==="mapping"&&v.type==="map"));
  assert.ok(fn.locals.some(v=>v.name==="items"&&v.type==="list"));
  assert.ok(fn.locals.some(v=>v.name==="a"&&v.type==="any"));
  assert.ok(fn.locals.some(v=>v.name==="number"&&v.type==="num"));
  assert.ok(opstream.some(o=>o.builtin==="push"));
  assert.ok(opstream.some(o=>o.builtin==="get"));
  assert.ok(opstream.some(o=>o.builtin==="set"));
  const buildTarget=path.join(work,"build_targets.cmd");
  const make=(src,exe)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+
   path.join(root,"include")+'" /Fe:"'+exe+'" "'+src+'" /link /Brepro';
  fs.writeFileSync(buildTarget,[
   "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 40",
   make(cTagged,exeTagged),"if errorlevel 1 exit /b 41",
   make(cGeneral,exeGeneral),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",buildTarget],root,30000);
  assert.equal(r.status,0,"tagged / historical General C11 build: "+r.stdout+"\n"+r.stderr);
  const actual=[];
  for(const exe of [exeTagged,exeGeneral]){
   const res=run(exe,[],work,13000);
   assert.equal(res.status,0,"General execution: "+res.stderr);
   actual.push(normalized(res.stdout));
   assert.equal(normalized(res.stdout),expected,
    "unexpected visible General collection behavior for "+path.basename(exe));
  }
  assert.equal(actual[0],actual[1],"General IR must match independent General parser");
  const rejected=[];
  for(const [mode,suffix] of [
   ["--ir36-native",".exe"],["--ir36-c11",".c"]]){
   const target=path.join(work,"forbidden"+suffix);
   const preserved="PROTECTED_PREEXISTING_CONTENT\r\n";
   fs.writeFileSync(target,preserved);
   const origSha=sha(target);
   const attempt=run(compiler,[mode,source,target],work);
   assert.notEqual(attempt.status,0,mode+" wrongly accepted dynamic IR");
   assert.match(attempt.stderr,/require --general-ir/);
   assert.equal(sha(target),origSha,mode+" overwrote the existing output");
   rejected.push(mode);
  }
  r=run(compiler,["--ir36-json",source],work);
  assert.notEqual(r.status,0,"legacy typed export must not misrepresent dynamic IR");
  const invalid=[
   ["list-key","fn main()->int{let a:list=list(1);print(a[\"key\"]);return 0;}"],
   ["map-type","fn main()->int{let a:map=map();push(a,1);return 0;}"],
   ["bad-arity","fn main()->int{let a:list=list(1);get(a);return 0;}"],
   ["typed-incompatible","fn main()->int{let a:bool=list();return 0;}"],
   ["fractional-int-local","fn main()->int{let a:int=2.5;return 0;}"],
   ["fractional-int-argument","fn use(n:int)->int{return n;}fn main()->int{print(use(2.5));return 0;}"],
   ["assert-type","fn main()->int{assert(123);return 0;}"]
  ];
  for(const [name,body] of invalid){
   const inp=path.join(work,name+".n3"),output=path.join(work,name+".c");
   fs.writeFileSync(inp,body+"\n");
   const v=run(compiler,["--general-ir",inp,output],work);
   assert.notEqual(v.status,0,"invalid dynamic program accepted: "+name);
   assert.ok(!fs.existsSync(output),"invalid program emitted output: "+name);
  }
  assert.equal(sha(baseline),baselineSha);
  assert.equal(sha(release),releaseSha);
  const receipt={
   status:"PASS",scope:"Macro A dynamic typed General IR",
   schema:"N3TIR38-v1",source_sha256:sha(source),
   optimized_ir_ops:opstream.length,used_opcodes:[...names].sort(),
   paths:["--general-ir tagged C11","--general historical C11"],
   output:expected,exact_output_match:true,
   fail_closed_modes:rejected,negative_programs:invalid.map(v=>v[0]),
   compiler_sha256:sha(compiler),
   source_hashes:{
    core:sha(path.join(root,"src","nod3_ir37_control_core.h")),
    emitter:sha(path.join(root,"src","nod3_ir37_general_emit.h")),
    dispatch:sha(path.join(root,"src","nod3_ir36_c11_emit.h")),
    test:sha(__filename)
   },
   gp36_untouched:true,gp36_compiler_sha256:baselineSha,
   gp36_release_sha256:releaseSha,full_General_native:false,NOD3_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_DYNAMIC_IR_GATE.json"),
                   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR38 dynamic tagged/General parity; "+
     opstream.length+" IR ops; "+invalid.length+" invalids rejected; native/C11 fail-closed; GP36 intact");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const name of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,name),{force:true});
 }
});
