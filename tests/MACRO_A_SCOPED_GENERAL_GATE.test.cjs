"use strict";
/* A single integrated Windows gate: scoped typed lowering, genuine short
 * circuit, nested loops, break/continue, function bool values, source-level
 * lexical shadowing, invalid source rejection, and PE/C11/General parity.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiled=path.join(build,"nod3c_unified.exe");
const old=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=17000)=>cp.spawnSync(bin,args,{cwd,encoding:"utf8",windowsHide:true,
 timeout,maxBuffer:200000});
const program=fs.readFileSync(path.join(root,"examples","typed_control","control.n3"),"utf8");
const expected="30\n40\n100\n13\n10\n11\n12\n13\n14\n15\n16\ntrue\nfalse\n20\n999\nseed\nseed!\nfirst\nsecond\n18\n68\n";
test("NOD3 Macro A single typed IR feeding four execution paths and GC profile",()=>{
 assert.ok(vc,"MSVC x64 is required for this Windows gate");
 const oldCompiler=sha(old),oldRelease=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const workspace=path.join(build,"macro_a_scope_gate");
 fs.mkdirSync(workspace,{recursive:true});
 const source=path.join(workspace,"app.n3"),
       outputC=path.join(workspace,"typed.c"),generalC=path.join(workspace,"general.c"),
       taggedC=path.join(workspace,"general_tagged.c"),
       native=path.join(workspace,"native.exe"),typed=path.join(workspace,"typed.exe"),
       general=path.join(workspace,"general.exe"),tagged=path.join(workspace,"general_tagged.exe");
 const bootstrap=path.join(workspace,"build.cmd");
 try{
  fs.writeFileSync(source,program);
  fs.copyFileSync(path.join(root,"examples","typed_control","helpers.n3"),
                  path.join(workspace,"helpers.n3"));
  fs.writeFileSync(bootstrap,[
   "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+
    '" /Fe:"'+typed+'" "'+outputC+'" /link /Brepro',
   "if errorlevel 1 exit /b 43",
   'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+
    '" /Fe:"'+general+'" "'+generalC+'" /link /Brepro',
   "if errorlevel 1 exit /b 44",
   'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+
    '" /Fe:"'+tagged+'" "'+taggedC+'" /link /Brepro',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  /* Rebuild unified source, then run two distinct code generators. */
  const buildCompiler=path.join(workspace,"compiler.cmd");
  fs.writeFileSync(buildCompiler,[
   "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",buildCompiler],root,25000);
  assert.equal(r.status,0,"unified compiler build "+r.stdout+"\n"+r.stderr);
  const help=run(compiled,["--help"],workspace);
  assert.equal(help.status,0);
  assert.match(help.stdout,/NOD3 typed-control compiler/);
  assert.match(help.stdout,/--ir36-native/);
  assert.doesNotMatch(help.stdout,/NOD3 GP34 native compiler/);
  const version=run(compiled,["--version"],workspace);
  assert.equal(version.status,0);
  assert.match(version.stdout,/1\.0 HOLD/);
  for(const [flag,target] of [
    ["--ir36-native",native],["--ir36-c11",outputC],
    ["--general-ir",taggedC],["--general",generalC]]){
   r=run(compiled,[flag,source,target],workspace);
   assert.equal(r.status,0,"codegen "+flag+" "+r.stderr);
  }
  const canonical=run(compiled,["--ir36-ir",source],workspace);
  assert.equal(canonical.status,0,canonical.stderr);
  const exported=JSON.parse(canonical.stdout);
  assert.equal(exported.schema,"N3TIR36-v1");
  assert.equal(exported.runtime_profiles.general_ir.division,"IEEE754-fractional");
  assert.equal(exported.runtime_profiles.general_ir.memory,"tracing-GC");
  assert.equal(exported.runtime_profiles.pe64_direct.division,"exact-integer-or-exit2");
  assert.ok(exported.functions.some(f=>f.returns==="bool"));
  const ops=exported.functions.flatMap(f=>f.ops.map(o=>o.op));
  assert.ok(ops.filter(x=>x==="jzero").length>=8);
  assert.ok(ops.filter(x=>x==="jump").length>=8);
  const opCount=ops.length;
  const buildC=path.join(workspace,"both_c.cmd");
  fs.writeFileSync(buildC,[
   "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+
    '" /Fe:"'+typed+'" "'+outputC+'" /link /Brepro',
   "if errorlevel 1 exit /b 43",
   'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+
    '" /Fe:"'+general+'" "'+generalC+'" /link /Brepro',
   "if errorlevel 1 exit /b 44",
   'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+path.join(root,"include")+
    '" /Fe:"'+tagged+'" "'+taggedC+'" /link /Brepro',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",buildC],root,27000);
  assert.equal(r.status,0,"C11 compilation "+r.stdout+"\n"+r.stderr);
  for(const exe of [native,typed,general,tagged]){
   const result=run(exe,[],workspace,12000);
   assert.equal(result.status,0,"runtime "+exe+" "+result.stderr);
   assert.equal(result.stdout.replace(/\r\n/g,"\n"),expected,
      "incorrect scoped/short-circuit semantics: "+exe);
   assert.equal(fs.readFileSync(path.join(workspace,"shared.txt"),"utf8"),"second");
  }
  /* General-tagged values are a real execution target now, not an
   * independently parsed source tree. Probe semantics where the native
   * bounded integer/heap design deliberately differs. */
  const fraction=path.join(workspace,"fraction.n3");
  fs.copyFileSync(path.join(root,"examples","general_ir","fractional_division.n3"),fraction);
  const fTagC=path.join(workspace,"fraction_tagged.c");
  const fGenC=path.join(workspace,"fraction_general.c");
  const fNative=path.join(workspace,"fraction_native.exe");
  const fTagExe=path.join(workspace,"fraction_tagged.exe");
  const fGenExe=path.join(workspace,"fraction_general.exe");
  for(const [flag,target] of [
    ["--general-ir",fTagC],["--general",fGenC],["--ir36-native",fNative]]){
    r=run(compiled,[flag,fraction,target],workspace);
    assert.equal(r.status,0,"fraction compile "+flag+" "+r.stderr);
  }
  const stress=path.join(workspace,"gc_stress.n3");
  fs.copyFileSync(path.join(root,"examples","general_ir","gc_cycle.n3"),stress);
  const sTagC=path.join(workspace,"stress_tagged.c");
  const sGenC=path.join(workspace,"stress_general.c");
  const sNatExe=path.join(workspace,"stress_native.exe");
  const sTagExe=path.join(workspace,"stress_tagged.exe");
  const sGenExe=path.join(workspace,"stress_general.exe");
  for(const [flag,target] of [
    ["--general-ir",sTagC],["--general",sGenC],["--ir36-native",sNatExe]]){
    r=run(compiled,[flag,stress,target],workspace);
    assert.equal(r.status,0,"stress compile "+flag+" "+r.stderr);
  }
  const subgate=path.join(workspace,"tagged_semantics.cmd");
  const cCommand=(output,exe)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+output+'" /link /Brepro';
  fs.writeFileSync(subgate,[
    "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 40",
    cCommand(fTagC,fTagExe),"if errorlevel 1 exit /b 42",
    cCommand(fGenC,fGenExe),"if errorlevel 1 exit /b 43",
    cCommand(sTagC,sTagExe),"if errorlevel 1 exit /b 44",
    cCommand(sGenC,sGenExe),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",subgate],root,30000);
  assert.equal(r.status,0,"tagged/fraction C build "+r.stdout+"\n"+r.stderr);
  for(const exe of [fTagExe,fGenExe]){
    const v=run(exe,[],workspace,12000);
    assert.equal(v.status,0,"General fractional division runtime "+v.stderr);
    assert.equal(v.stdout.replace(/\r\n/g,"\n"),"3.5\n");
  }
  const integralOnly=run(fNative,[],workspace,12000);
  assert.equal(integralOnly.status,2,
    "native exact-integer division must reject fractional result");
  for(const exe of [sTagExe,sGenExe]){
    const v=run(exe,[],workspace,12000);
    assert.equal(v.status,0,"managed heap runtime "+v.stderr);
    assert.equal(v.stdout.replace(/\r\n/g,"\n"),"17001\n");
  }
  const monotonic=run(sNatExe,[],workspace,12000);
  assert.equal(monotonic.status,2,
    "process-lifetime native heap should exhaust on >64 MiB churn");
  const taggedBridge={
    fractional_division_print:"3.5",
    native_fraction_exit_code:integralOnly.status,
    managed_gc_string_length:17001,
    native_process_lifetime_heap_exit_code:monotonic.status,
    same_typed_IR_to_general_tagged_runtime:true,
    general_baseline_semantics_matched:true
  };
  const rejects=[
   ['out-of-scope','fn main()->int{{let secret:int=5;}print(secret);return 0;}'],
   ['duplicate-local','fn main()->int{let v:int=1;let v:int=2;return 0;}'],
   ['break-outside-loop','fn main()->int{break;return 0;}'],
   ['continue-outside-loop','fn main()->int{continue;return 0;}'],
   ['bad-logic-type','fn main()->int{if(1 and true){print(1);}return 0;}']
  ];
  for(const [name,body] of rejects){
   const inp=path.join(workspace,"invalid_"+name+".n3"),
         exe=path.join(workspace,"invalid_"+name+".exe");
   fs.writeFileSync(inp,body+"\n");
   r=run(compiled,["--ir36-native",inp,exe],workspace);
   assert.notEqual(r.status,0,name+" invalid program was accepted");
   assert.ok(!fs.existsSync(exe),name+" invalid program emitted a PE");
  }
  // Old GP36 is immutable and cannot parse these new constructs.
  const oldRejected=run(old,["--ir36-native",source,
                               path.join(workspace,"old_unsupported.exe")],workspace);
  assert.notEqual(oldRejected.status,0);
  assert.equal(sha(old),oldCompiler);
  assert.equal(sha(zip),oldRelease);
  const report={status:"PASS",scope:"N3TIR36 shared typed control-flow General parity",
     source_sha256:sha(source),helper_sha256:sha(path.join(workspace,"helpers.n3")),
     source_count:2,optimized_ir_op_count:opCount,
     paths_verified:["PE64-direct","C11-shared-IR-MSVC","General-C11-MSVC","General-IR-tagged-C11-MSVC"],
     stdout:expected,tagged_runtime_bridge:taggedBridge,
     fail_closed_invalid_programs:rejects.map(x=>x[0]),
     short_circuit_skipped_side_effects:true,lexical_shadowing:true,
     inferred_locals:true,bool_print:true,effectful_expression_statements:true,
     persistent_text_io:true,
     loop_break_continue:true,bool_return_and_nested_call:true,
     namespaced_import_and_nested_loops:true,cli_help_and_version_current:true,
     compiler_sources_sha256:{
      entry:sha(path.join(root,"src","nod3c_unified_entry.c")),
      typed_control_lowering:sha(path.join(root,"src","nod3_ir37_control_core.h")),
      typed_c11_emitter:sha(path.join(root,"src","nod3_ir36_c11_emit.h")),
      tagged_general_ir_emitter:sha(path.join(root,"src","nod3_ir37_general_emit.h")),
      typed_c11_runtime:sha(path.join(root,"include","nod3_ir36_c11_runtime.h")),
      gate:sha(__filename)
     },
     compile_gp36_baseline_unchanged:true,
     compiler_sha256:sha(compiled),baseline_gp36_sha256:oldCompiler,
     baseline_release_sha256:oldRelease,full_General_native:false,
     NOD3_1_0:"HOLD"};
  fs.writeFileSync(path.join(build,"MACRO_A_SCOPED_GENERAL_GATE.json"),JSON.stringify(report,null,2)+"\n");
  console.log("[PASS] Scoped PE64/typed-C11/General-C11/tagged-IR-C11 parity, "+opCount+" IR ops; "+
              rejects.length+" invalid programs rejected; old GP36 unchanged");
 }finally{
  fs.rmSync(workspace,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const name of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"]){
   fs.rmSync(path.join(build,name),{force:true});
  }
 }
});
