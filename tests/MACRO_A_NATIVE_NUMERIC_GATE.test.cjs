"use strict";
/* N3TIR42: direct PE64 IEEE-754 numeric subset vs General C11 oracle.
 * 1) rebuild just the compiler through MSVC
 * 2) emit x86-64 PE directly from IR, with NO downstream C compiler/linker
 * 3) compile independent General C11 oracle and compare actual executions
 * 4) verify invalid inputs do not change user files, preserve frozen GP36.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const baseline=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(bin,args,cwd,timeout=18000)=>cp.spawnSync(bin,args,{cwd,encoding:"utf8",timeout,
 windowsHide:true,maxBuffer:1500000});
const expected=["3.5","3.5","-2.25","0.75","0.125","7","42","6","-0.125","3","-3",""].join("\n");
test("N3TIR42: generated PE64 executable uses native SSE2 IEEE754 arithmetic, direct no-link output",()=>{
 assert.ok(vc,"MSVC x64 developer environment needed to bootstrap compiler");
 const oldCompiler=hash(baseline),oldZip=hash(zip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_numeric_pe_gate");
 fs.mkdirSync(work,{recursive:true});
 const fixture=path.join(work,"arithmetic.n3");
 const pe=path.join(work,"direct.exe");
 const oracleC=path.join(work,"general.c"),oracleExe=path.join(work,"general.exe");
 try{
  fs.copyFileSync(path.join(root,"examples","general_ir","native_num_ieee754.n3"),fixture);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,27000);
  assert.equal(r.status,0,"compiling NOD3 compiler "+r.stdout+"\n"+r.stderr);
  r=run(compiler,["--help"],work);
  assert.equal(r.status,0);
  assert.match(r.stdout,/--ir42-native-num/);
  const ir=run(compiler,["--ir36-ir",fixture],work);
  assert.equal(ir.status,0,"IR generation "+ir.stderr);
  const irData=JSON.parse(ir.stdout);
  assert.deepEqual(irData.supported_targets,["general-ir","pe64-numeric"]);
  assert.equal(irData.runtime_profiles.pe64_numeric.native_codegen,true);
  assert.equal(irData.runtime_profiles.pe64_numeric.memory,"stack-only");
  assert.ok(irData.functions.length>=4);
  assert.ok(irData.functions.flatMap(f=>f.ops).some(x=>x.op==="num-constant"));
  r=run(compiler,["--ir42-native-num",fixture,pe],work);
  assert.equal(r.status,0,"direct native PE emit "+r.stdout+"\n"+r.stderr);
  const byBatch=path.join(work,"batch_numeric.exe");
  r=run("cmd.exe",["/d","/c",path.join(root,
    "tools/legacy-windows/BUILD_NOD3_NUMERIC_PE_WINDOWS.bat"),fixture,byBatch],work,18000);
  assert.equal(r.status,0,"linker-free batch build "+r.stdout+"\n"+r.stderr);
  assert.equal(hash(byBatch),hash(pe),"batch and CLI generated PE must be byte-identical");
  const nativeSize=fs.statSync(pe).size;
  assert.ok(nativeSize<40000,"numeric direct PE unexpectedly huge");
  const bytes=fs.readFileSync(pe);
  assert.equal(bytes.toString("ascii",0,2),"MZ");
  const offset=bytes.readUInt32LE(0x3c);
  assert.equal(bytes.toString("ascii",offset,offset+4),"PE\0\0");
  assert.equal(bytes.readUInt16LE(offset+4),0x8664,"PE AMD64");
  assert.equal(bytes.readUInt16LE(offset+24),0x20b,"PE32+");
  const nativeRun=run(pe,[],work,14000);
  assert.equal(nativeRun.status,0,"native executable exited "+nativeRun.stderr);
  assert.equal(norm(nativeRun.stdout),expected,"native numeric stdout");
  r=run(compiler,["--general-ir",fixture,oracleC],work);
  assert.equal(r.status,0,"General oracle emitter "+r.stderr);
  const compileOracle=path.join(work,"oracle.cmd");
  fs.writeFileSync(compileOracle,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 42",
    'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+
      path.join(root,"include")+'" /Fe:"'+oracleExe+'" "'+oracleC+'" /link /Brepro',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",compileOracle],root,24000);
  assert.equal(r.status,0,"oracle C11 compile "+r.stdout+"\n"+r.stderr);
  const oracle=run(oracleExe,[],work,13000);
  assert.equal(oracle.status,0,"General oracle exited "+oracle.stderr);
  assert.equal(norm(oracle.stdout),expected,"General numeric stdout");
  assert.equal(norm(nativeRun.stdout),norm(oracle.stdout),"PE64 vs C11 General mismatch");
  const negatives=[
    ["heap-list","fn main()->int { let xs:list=list(1,2);print(xs);return 0; }","compile"],
    ["heap-string","fn main()->int { print(\"unsupported\");return 0; }","compile"],
    ["explicit-gc","fn main()->int { gc();return 0; }","compile"],
    ["modulo-by-zero","fn main()->int {let x:int=8%0;print(x);return 0; }","runtime"],
    ["modulo-fraction","fn main()->int {let x:num=5.5%2.0;print(x);return 0; }","runtime"],
    ["division-zero","fn main()->int { let v:num=3.0/0.0;print(v);return 0; }","runtime"],
    ["nonintegral-int","fn main()->int {var x:int=0;x=7.0/2.0;print(x);return 0;}","runtime"],
    ["decimal-not-exact","fn main()->int {let x:num=1.0/3.0;print(x);return 0;}","runtime"]
  ];
  for(const [name,source,kind] of negatives){
   const input=path.join(work,name+".n3"),
     dest=path.join(work,name+".exe");
   fs.writeFileSync(input,source+"\n");
   if(kind==="compile")fs.writeFileSync(dest,"NATIVE-DESTINATION-PRESERVE");
   const compiled=run(compiler,["--ir42-native-num",input,dest],work);
   if(kind==="compile"){
    assert.notEqual(compiled.status,0,"unsupported source accepted "+name);
    assert.equal(fs.readFileSync(dest,"utf8"),"NATIVE-DESTINATION-PRESERVE",
     "native target overwritten for rejected "+name);
   }else{
    assert.equal(compiled.status,0,"bad runtime source failed compile "+name+" "+compiled.stderr);
    const executed=run(dest,[],work);
    assert.equal(executed.status,2,"expected safe native exit code 2 "+name+" "+executed.stderr);
   }
  }
  assert.equal(hash(baseline),oldCompiler,"GP36 EXE unexpectedly changed");
  assert.equal(hash(zip),oldZip,"GP36 ZIP unexpectedly changed");
  const receipt={
   status:"PASS",schema:"N3TIR42-native-num-v1",
   compiler_sha256:hash(compiler),fixture_sha256:hash(fixture),
   native_pe64_sha256:hash(pe),native_pe64_bytes:nativeSize,
   general_c11_oracle_bytes:fs.statSync(oracleExe).size,
   direct_x86_64_pe:true,no_external_codegen_for_native_output:true,
   SSE2_IEEE754:true,bool_and_control_flow:true,nested_functions:true,
   decimal_print_contract:"exact decimal up to six fractional digits, abs<=1e9",
   stdout_parity:true,actual_stdout:norm(nativeRun.stdout),
   invalid_inputs:negatives.map(([name,,kind])=>({name,kind})),
   frozen_gp36_sha256:oldCompiler,frozen_gp36_zip_sha256:oldZip,
   native_heap:false,native_gc:false,native_graphs:false,
   full_general_native:false,NOD3_1_0:"HOLD",
   source_hashes:{
    emitter:hash(path.join(root,"src","nod3_ir42_native_num.h")),
    entry:hash(path.join(root,"src","nod3c_unified_entry.c")),
    dispatcher:hash(path.join(root,"src","nod3_ir36_c11_emit.h")),
    test:hash(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_NUMERIC_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] native PE64 IEEE754 SSE2 vs General-C11; "+nativeSize+
    " PE bytes, "+negatives.length+" negative cases, GP36 frozen");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:110});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
