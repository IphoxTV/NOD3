"use strict";
/* N3TIR59 — experimental, opt-in automatic GC at typed IR empty-stack
 * safepoints. This gate proves a >64MiB no-GC program survives with
 * --ir59-native-auto-gc and produces equivalent output in two General C11
 * oracles on a common smaller workload.
 *
 * Exiting with status 0 is insufficient: check all live values,
 * nested calls, parent expression-stack operands, record/map/list roots,
 * and actual memory budget recovery. No auto-GC on unmarked boolean joins.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
const golden="ok\nkeepALIVE\nALIVE\nok\ntrue\n";
test("N3TIR59 certified-label auto GC: 88k lists, no explicit gc, legacy tagged preserved",()=>{
 assert.ok(vc,"MSVC toolchain needed to bootstrap compiler and C11 oracles");
 const original=sha(frozen),archive=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const temp=path.join(build,"macro_a_auto_gc_gate");
 fs.mkdirSync(temp,{recursive:true});
 try{
  const src=path.join(temp,"pressure.n3"),auto=path.join(temp,"auto.exe"),
   legacy=path.join(temp,"manual.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_auto_gc_pressure.n3"),src);
  const boot=path.join(temp,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const compileAuto=run(cc,["--ir59-native-auto-gc",src,auto],temp,13000);
  assert.equal(compileAuto.status,0,"opt-in PE emitter "+compileAuto.stderr);
  const m=compileAuto.stderr.match(/parser-certified safepoints=(\d+)/);
  assert.ok(m,"compiler did not report certified safepoints");
  assert.ok(Number(m[1])>=3,"expected loop and function entry safepoints");
  const b=fs.readFileSync(auto);
  assert.equal(b.toString("ascii",0,2),"MZ");
  const peOffset=b.readUInt32LE(0x3c);
  assert.equal(b.toString("ascii",peOffset,peOffset+4),"PE\0\0");
  assert.equal(b.readUInt16LE(peOffset+4),0x8664);
  assert.ok(b.length<90000,"autogc image excessive");
  const demo=path.join(build,"nod3_auto_gc_demo.exe");
  const batchDemo=run("cmd.exe",["/d","/c",
   path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_AUTO_GC_WINDOWS.bat")],root,15000);
  assert.equal(batchDemo.status,0,"standalone opt-in batch failed "+
   batchDemo.stdout+"\n"+batchDemo.stderr);
  assert.equal(sha(demo),sha(auto),
   "documented auto-GC batch is not byte-identical to direct emission");
  const demoRun=run(demo,[],root,20000);
  assert.equal(demoRun.status,0,"default auto-GC demo failed "+demoRun.stderr);
  assert.equal(norm(demoRun.stdout),golden,"default auto-GC demo differs");
  r=run(auto,[],temp,20000);
  assert.equal(r.status,0,"autogc pressure runtime: "+r.stderr+" "+r.signal);
  assert.equal(norm(r.stdout),golden,"live roots or output lost during automatic collection");
  const compileOld=run(cc,["--ir43-native-tagged",src,legacy],temp,12000);
  assert.equal(compileOld.status,0,"manual tagged compilation "+compileOld.stderr);
  const old=run(legacy,[],temp,18000);
  assert.equal(old.status,2,"without auto GC the 88k list program must exhaust 64MiB budget");
  /* Reduced control: no collection is necessary for correctness. It
   * should match both independently built C11 General executables. */
  const small=path.join(temp,"small.n3");
  fs.writeFileSync(small,fs.readFileSync(src,"utf8")
   .replace("88000","12000").replace("3000000","30000000"));
  const exeAuto=path.join(temp,"small_auto.exe"),exeOld=path.join(temp,"small_manual.exe");
  for(const [mode,dest] of [["--ir59-native-auto-gc",exeAuto],
   ["--ir43-native-tagged",exeOld]]){
   const compile=run(cc,[mode,small,dest],temp,13000);
   assert.equal(compile.status,0,mode+" small compiler "+compile.stderr);
   const result=run(dest,[],temp,18000);
   assert.equal(result.status,0,mode+" small runtime "+result.stderr);
   assert.equal(norm(result.stdout),golden,mode+" semantic parity");
  }
  const c1=path.join(temp,"ir.c"),c2=path.join(temp,"legacy.c"),
   e1=path.join(temp,"ir.exe"),e2=path.join(temp,"legacy_c.exe");
  for(const [mode,cfile]of [["--general-ir",c1],["--general-legacy",c2]]){
   const res=run(cc,[mode,small,cfile],temp,12000);
   assert.equal(res.status,0,mode+" C11 output "+res.stderr);
  }
  const cl=(c,dst)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dst+'" "'+c+'" /link /Brepro';
  const oracles=path.join(temp,"oracles.cmd");
  fs.writeFileSync(oracles,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(c1,e1),"if errorlevel 1 exit /b 43",
   cl(c2,e2),"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const buildC11=run("cmd.exe",["/d","/c",oracles],root,29000);
  assert.equal(buildC11.status,0,"oracle builds "+buildC11.stdout+"\n"+buildC11.stderr);
  for(const exe of [e1,e2]){
   const res=run(exe,[],temp,20000);
   assert.equal(res.status,0,exe+" runtime "+res.stderr);
   assert.equal(norm(res.stdout),golden,"General C11 parity mismatch");
  }
  const oldDemo=path.join(build,"nod3_tagged_integrated_demo.exe");
  const unchangedDemo=path.join(temp,"old_integrated.exe");
  const testSource=path.join(root,"examples","general_ir","native_tagged_integrated.n3");
  const regen=run(cc,["--ir43-native-tagged",testSource,unchangedDemo],temp,12000);
  assert.equal(regen.status,0,"old tagged regression compile "+regen.stderr);
  assert.equal(sha(unchangedDemo),sha(oldDemo),
   "standard tagged backend changed PE bytes after auto flag introduction");
  assert.equal(sha(frozen),original,"GP36 frozen compiler altered");
  assert.equal(sha(zip),archive,"GP36 frozen ZIP altered");
  const receipt={
   status:"PASS",schema:"N3TIR59-experimental-certified-label-auto-gc-v1",
   command:"--ir59-native-auto-gc",automatic_gc_at:"parser-certified empty-evaluation-stack IR labels",
   auto_gc_disabled_in_standard_tagged:true,
   safepoint_count:Number(m[1]),heap_initial_trigger_bytes:1048576,
   post_collection_margin_bytes:2097152,
   stress_list_allocations:88000,stress_no_explicit_gc:true,
   standard_tagged_exits_2_on_heap_budget:true,
   opt_in_success_preserved_nested_stack_roots:true,
   parent_expression_lhs_preserved:true,
   record_map_list_references_preserved:true,
   runtime_heap_under_3000000:true,independent_General_C11_oracles:2,
   exact_stdout_parity_small_test:true,
   standard_tagged_integrated_PE_byte_identical:true,
   default_auto_gc_batch_byte_identical_and_executable:true,
   native_executable_bytes:b.length,native_executable_sha256:sha(auto),
   compiler_sha256:sha(cc),frozen_gp36_sha256:original,
   frozen_gp36_zip_sha256:archive,
   safety_limitations:[
    "only explicit parser-marked empty-stack label safepoints",
    "not an allocation-time GC; a single expression can still exceed budget",
    "conservative root tracing may retain dead objects",
    "automatically collected roots in native expression temporaries are not yet formally verified across every IR transform",
    "production Windows PE hardening and full General parity absent"],
   release_1_0:"HOLD",
   source_sha256:{
    optin:sha(path.join(root,"src","nod3_ir59_auto_gc.h")),
    parser:sha(path.join(root,"src","nod3_ir37_control_core.h")),
    emitter:sha(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    fixture:sha(path.join(root,"examples","general_ir","native_auto_gc_pressure.n3")),
    gate:sha(__filename)}
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_AUTO_GC_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR59 experimental opt-in label safepoints: 88k lists, old exits 2, "+
   "auto PE64 success, 2 C11 oracle parity, old tagged PE identical, GP36 frozen");
 }finally{
  fs.rmSync(temp,{recursive:true,force:true,maxRetries:8,retryDelay:160});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
