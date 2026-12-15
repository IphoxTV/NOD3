"use strict";
/* N3TIR41: integration of the pre-existing graph evaluator with shared IR,
 * and long-lived GC roots across nested calls/builtins/records.
 * Each test program is copied to an isolated work directory; graph import
 * paths and all side effects remain contained there. */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),outdir=path.join(root,"build_general","unified");
const exe=path.join(outdir,"nod3c_unified.exe");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const frozenZip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=25000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2000000});
test("N3TIR41: imported graph eval + seek + record + GC-root semantics, dual General backends",()=>{
 assert.ok(vc,"Visual Studio x64 Developer toolchain required");
 const oldHash=hash(frozen),oldZip=hash(frozenZip);
 fs.mkdirSync(outdir,{recursive:true});
 const work=path.join(outdir,"macro_a_graph_gc_gate");
 fs.mkdirSync(work,{recursive:true});
 const cases=[
  ["graph_gc_bridge","graph+record+GC roots"],
  ["graph_bridge","pre-existing graph call and seek"],
  ["hybrid_program","pre-existing mixed graph, record, GC"]
 ];
 const outcome=[];
 try{
  fs.mkdirSync(path.join(work,"graphs"),{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general","graphs","parabola.n3"),
    path.join(work,"graphs","parabola.n3"));
  for(const [basename] of cases)
   fs.copyFileSync(path.join(root,"examples","general",basename+".n3"),
     path.join(work,basename+".n3"));
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,28000);
  assert.equal(r.status,0,"unified bootstrap "+r.stdout+"\n"+r.stderr);
  for(const [basename,description] of cases){
   const src=path.join(work,basename+".n3");
   const irout=run(exe,["--ir36-ir",src],work);
   assert.equal(irout.status,0,basename+" JSON export "+irout.stderr);
   const json=JSON.parse(irout.stdout);
   assert.equal(json.schema,"N3TIR41-v1");
   assert.equal(json.semantics,"typed-general-graph-v1");
   assert.deepEqual(json.supported_targets,["general-ir"]);
   assert.equal(json.graphs.length,1);
   assert.equal(json.graphs[0].inputs,1);
   assert.equal(json.graphs[0].seek,true);
   const ops=json.functions.flatMap(fn=>fn.ops);
   const graphOps=ops.filter(op=>op.op==="graph-call");
   assert.ok(graphOps.length>=2,basename+" must call graph & graph seek");
   assert.ok(graphOps.some(op=>op.graph_seek===true));
   assert.ok(graphOps.some(op=>op.graph_seek===false));
   assert.ok(graphOps.every(op=>op.graph_args===1));
   const tagged=path.join(work,basename+"_typed.c");
   const legacy=path.join(work,basename+"_legacy.c");
   for(const [mode,dst] of [["--general-ir",tagged],["--general",legacy]]){
    r=run(exe,[mode,src,dst],work,17000);
    assert.equal(r.status,0,basename+" "+mode+" "+r.stderr);
   }
   const cmd=path.join(work,basename+"_compile.cmd");
   const cl=(c,e)=>'cl /nologo /Od /std:c11 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /wd4505 /wd4702 /I"'+
    path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
   const exeTagged=path.join(work,basename+"_typed.exe");
   const exeLegacy=path.join(work,basename+"_legacy.exe");
   fs.writeFileSync(cmd,["@echo off",'call "'+vc+'" >NUL',
     "if errorlevel 1 exit /b 30",cl(tagged,exeTagged),"if errorlevel 1 exit /b 31",
     cl(legacy,exeLegacy),"exit /b %errorlevel%"
   ].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",cmd],root,29000);
   assert.equal(r.status,0,basename+" MSVC "+r.stdout+"\n"+r.stderr);
   const results=[];
   for(const file of [exeTagged,exeLegacy]){
    const executed=run(file,[],work,18000);
    assert.equal(executed.status,0,basename+" runtime "+file+" "+executed.stderr);
    results.push(norm(executed.stdout));
   }
   assert.equal(results[0],results[1],basename+" graph/GC differential mismatch");
   if(basename==="graph_gc_bridge"){
    const lines=results[0].trim().split("\n");
    assert.deepEqual(lines,[
     "graph 16 25","record node 16 true",
     "function gc_survives","two-roots arg_a_arg_b",
     "iterations 48 48","gc true"
    ]);
    assert.ok(ops.filter(op=>op.op==="graph-call").length>=2);
    assert.ok(ops.some(op=>op.op==="record-new"));
    assert.ok(ops.filter(op=>op.op==="builtin"&&op.builtin==="gc").length>=2);
   }
   outcome.push({
    name:basename,description,schema:json.schema,
    graph_calls:graphOps.length,ir_ops:ops.length,
    output_sha256:crypto.createHash("sha256").update(results[0]).digest("hex"),
    backend_parity:true
   });
  }
  for(const mode of ["--ir36-native","--ir36-c11","--ir36-json"]){
   const file=path.join(work,"graph_gc_bridge.n3");
   const outfile=path.join(work,"must_stay_"+mode.replace(/[^a-z]/g,"")+(mode==="--ir36-native"?".exe":".c"));
   const old="PRESERVE ME";
   if(mode!=="--ir36-json")fs.writeFileSync(outfile,old);
   const args=mode==="--ir36-json"?[mode,file]:[mode,file,outfile];
   const bad=run(exe,args,work);
   assert.notEqual(bad.status,0,"unsupported PE/bounded IR target "+mode);
   if(mode!=="--ir36-json")
    assert.equal(fs.readFileSync(outfile,"utf8"),old,"must not overwrite existing output");
  }
  const badInputs=[
   ["wrong-arity","graph \"graphs/parabola.n3\" as p;fn main()->int{p();return 0;}"],
   ["string-argument","graph \"graphs/parabola.n3\" as p;fn main()->int{p(\"bad\");return 0;}"],
   ["undefined-graph","fn main()->int{print(invalid_graph(2));return 0;}"]
  ];
  for(const [name,src] of badInputs){
   const input=path.join(work,"bad_"+name+".n3"),generated=path.join(work,"bad_"+name+".c");
   fs.writeFileSync(input,src+"\n");
   const bad=run(exe,["--general-ir",input,generated],work);
   assert.notEqual(bad.status,0,name+" should be rejected");
   assert.ok(!fs.existsSync(generated),"invalid graph emitted C "+name);
  }
  assert.equal(hash(frozen),oldHash,"GP36 compiler mutated");
  assert.equal(hash(frozenZip),oldZip,"GP36 ZIP mutated");
  const receipt={
   status:"PASS",schema:"N3TIR41-v1",case_count:cases.length,
   cases:outcome,programs_compiled:6,programs_executed:6,
   graph_kernel:"pre-existing emit_c11_app_stream",
   gc_root_lifetime:"arguments kept in registered caller stack across callee GC",
   gc_collected_in_callee:true,negative_inputs:badInputs.map(x=>x[0]),
   native_modes_blocked:["--ir36-native","--ir36-c11","--ir36-json"],
   compiler_sha256:hash(exe),frozen_gp36_sha256:oldHash,
   frozen_gp36_zip_sha256:oldZip,
   source_hashes:{
    ir:hash(path.join(root,"src","nod3_ir37_control_core.h")),
    graph_emitter:hash(path.join(root,"src","nod3_ir41_graph_emit.h")),
    general_emitter:hash(path.join(root,"src","nod3_ir37_general_emit.h")),
    dispatcher:hash(path.join(root,"src","nod3_ir36_c11_emit.h")),
    gate:hash(__filename)
   },
   complete_general_parser:false,native_graphs:false,native_tagged_gc:false,
   NOD3_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(outdir,"MACRO_A_GRAPH_GC_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR41 graph+seek+records+GC roots; "+
    outcome.map(x=>x.name+":"+x.ir_ops).join(", ")+" IR; six C11 binaries; GP36 preserved");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:110});
  for(const item of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(outdir,item),{force:true});
 }
});
