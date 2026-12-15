"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const baseline=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",timeout,windowsHide:true,maxBuffer:1000000});
const normal=x=>x.replace(/\r\n/g,"\n");
const expected=["Ada","Temp","10","29","30","Ada","30","two","nil","Person","Bundle","30","3","5",""].join("\n");
test("N3TIR39: nominal records, GC scope clearing and frozen native baseline",()=>{
 assert.ok(vc,"MSVC x64 tools required");
 const oldHash=sha(baseline),zipHash=sha(release);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_record_gate");fs.mkdirSync(work,{recursive:true});
 const source=path.join(work,"record.n3");
 const taggedC=path.join(work,"tagged.c"),generalC=path.join(work,"general.c");
 const taggedExe=path.join(work,"tagged.exe"),generalExe=path.join(work,"general.exe");
 try{
  fs.copyFileSync(path.join(root,"examples","general_ir","records_and_gc.n3"),source);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,25000);
  assert.equal(r.status,0,"compiler build "+r.stdout+"\n"+r.stderr);
  const irRun=run(compiler,["--ir36-ir",source],work);
  assert.equal(irRun.status,0,"IR export "+irRun.stderr);
  const ir=JSON.parse(irRun.stdout);
  assert.equal(ir.schema,"N3TIR39-v1");
  assert.equal(ir.semantics,"typed-nominal-record-v1");
  assert.deepEqual(ir.supported_targets,["general-ir"]);
  assert.deepEqual(ir.record_types.map(x=>x.name),["Person","Bundle"]);
  assert.deepEqual(ir.record_types[0].fields.map(x=>x.name),["name","age","active"]);
  assert.equal(ir.record_types[1].fields[0].type,"Person");
  assert.equal(ir.numeric.kind,"IEEE754-double");
  assert.equal(ir.memory.kind,"tracing-GC");
  const ops=ir.functions.flatMap(fn=>fn.ops);
  const names=new Set(ops.map(op=>op.op));
  for(const name of ["record-new","record-get","record-set","root-clear","builtin"])
   assert.ok(names.has(name),"opcode absent "+name);
  assert.ok(ops.some(op=>op.op==="record-get"&&op.field==="owner"));
  assert.ok(ops.some(op=>op.op==="record-set"&&op.field==="age"));
  assert.ok(ops.filter(op=>op.op==="root-clear").length>=6);
  for(const [mode,dst] of [["--general-ir",taggedC],["--general",generalC]]){
   r=run(compiler,[mode,source,dst],work);
   assert.equal(r.status,0,mode+" rejected record: "+r.stderr);
  }
  const buildCmd=path.join(work,"targets.cmd");
  const cl=(src,exe)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+src+'" /link /Brepro';
  fs.writeFileSync(buildCmd,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   cl(taggedC,taggedExe),"if errorlevel 1 exit /b 42",cl(generalC,generalExe),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",buildCmd],root,30000);
  assert.equal(r.status,0,"C11 compilation "+r.stdout+"\n"+r.stderr);
  for(const exe of [taggedExe,generalExe]){
   const out=run(exe,[],work,18000);
   assert.equal(out.status,0,exe+" runtime "+out.stderr);
   assert.equal(normal(out.stdout),expected,"record/GC semantics "+exe);
  }
  const blocked=["--ir36-native","--ir36-c11","--ir36-json"];
  for(const mode of blocked){
   const legacy=mode==="--ir36-json";
   const target=path.join(work,"preserved_"+mode.replace(/[^a-z]/g,"")+(mode==="--ir36-native"?".exe":".c"));
   const preserved="PREEXISTING DESTINATION";
   if(!legacy)fs.writeFileSync(target,preserved);
   const args=legacy?[mode,source]:[mode,source,target];
   const refused=run(compiler,args,work);
   assert.notEqual(refused.status,0,"unsafe backend accepted record: "+mode);
   if(!legacy)assert.equal(fs.readFileSync(target,"utf8"),preserved);
  }
  const cases=[
   ["missing-field",'type Person { age:int; } fn main()->int {let p:Person=Person(3);print(p.unknown);return 0;}'],
   ["wrong-constructor",'type Person { age:int; } fn main()->int {let p:Person=Person();return 0;}'],
   ["wrong-field-arg",'type Person { age:int; } fn main()->int {let p:Person=Person("bad");return 0;}'],
   ["wrong-field-write",'type Person { age:int; } fn main()->int {var p:Person=Person(2);p.age="bad";return 0;}'],
   ["nominal-mismatch",'type A { age:int; } type B { age:int; } fn main()->int {let x:A=B(1);return 0;}'],
   ["nonrecord-get",'fn main()->int {let p:int=4;print(p.age);return 0;}'],
   ["nonrecord-set",'fn main()->int {var p:int=4;p.age=5;return 0;}'],
   ["out-of-scope",'type P { age:int; } fn main()->int {{let p:P=P(1);}print(p.age);return 0;}']
  ];
  for(const [name,sourceText] of cases){
   const inp=path.join(work,name+".n3"),dst=path.join(work,name+".c");
   fs.writeFileSync(inp,sourceText+"\n");
   const refused=run(compiler,["--general-ir",inp,dst],work);
   assert.notEqual(refused.status,0,"invalid record accepted "+name);
   assert.ok(!fs.existsSync(dst),"invalid record wrote output "+name);
  }
  assert.equal(sha(baseline),oldHash);
  assert.equal(sha(release),zipHash);
  const receipt={
   status:"PASS",schema:ir.schema,semantics:ir.semantics,optimized_ir_ops:ops.length,
   source_sha256:sha(source),record_types:ir.record_types,
   root_clear_ops:ops.filter(x=>x.op==="root-clear").length,
   paths:["tagged General IR C11","historical General C11"],
   output:expected,output_parity:true,lexical_gc_collection:true,
   invalid:cases.map(x=>x[0]),blocked_modes:blocked,
   immutable_destinations:true,compiler_sha256:sha(compiler),
   gp36_sha256:oldHash,gp36_zip_sha256:zipHash,
   source_hashes:{
    core:sha(path.join(root,"src","nod3_ir37_control_core.h")),
    emitter:sha(path.join(root,"src","nod3_ir37_general_emit.h")),
    exporter:sha(path.join(root,"src","nod3_ir36_c11_emit.h")),
    test:sha(__filename)
   },
   full_general_native:false,NOD3_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_RECORD_SCOPE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR39 nominal records & lexical GC; "+ops.length+" ops; "+
              cases.length+" invalid records rejected; GP36 immutable");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
