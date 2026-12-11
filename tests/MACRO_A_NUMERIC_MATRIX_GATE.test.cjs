"use strict";
/* N3TIR42 numeric PE64 differential suite, isolated to a temporary folder. */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const baseline=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
      zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=15000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",timeout,
 windowsHide:true,maxBuffer:1500000});
const normalize=s=>s.replace(/\r\n/g,"\n");
const programs=[
 ["forward",
  "fn main()->int{print(combine(1.25,2.5));return 0;}\n"+
  "fn combine(a:num,b:num)->num{return a+b;}",
  "3.75\n"],
 ["recursive",
  "fn fib(n:int)->int{if(n<2){return n;}return fib(n-1)+fib(n-2);}\n"+
  "fn main()->int{print(fib(8));return 0;}",
  "21\n"],
 ["signed_modulo",
  "fn main()->int{print(-19%4);print(19%-4);print(-19%-4);return 0;}",
  "-3\n3\n-3\n"],
 ["control_flow",
  "fn main()->int{var n:int=0;var s:num=0.0;"+
  "while(n<16){if(n<8){s=s+0.25;}else{s=s-0.125;}n=n+1;}"+
  "print(s);print(n);return 0;}",
  "1\n16\n"],
 ["boolean_logic",
  "fn main()->int{if(2.5>2.0 and not false){print(7);}else{print(8);}"+
  "if(1.25!=1.5){print(9);}return 0;}",
  "7\n9\n"],
 ["decimal_boundary",
  "fn main()->int{let negative_zero:num=-0.0;print(negative_zero);"+
  "print(0.000001);print(0.00001);return 0;}",
  "-0\n1e-06\n1e-05\n"]
];
test("N3TIR42: six direct native numeric PE64s vs six historical General executables",()=>{
 assert.ok(vc,"MSVC x64 required for historical oracle compilation");
 fs.mkdirSync(build,{recursive:true});
 const oldGp=sha(baseline),oldZip=sha(zip);
 const work=path.join(build,"macro_a_numeric_matrix");
 fs.mkdirSync(work,{recursive:true});
 try{
  const cc=["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 60"];
  const cases=[];
  for(const [name,source,expected] of programs){
   const input=path.join(work,name+".n3"),
    pe=path.join(work,name+"_native.exe"),
    generalC=path.join(work,name+"_general.c"),
    generalExe=path.join(work,name+"_general.exe");
   fs.writeFileSync(input,source+"\n");
   let r=run(compiler,["--ir36-ir",input],work);
   assert.equal(r.status,0,name+" IR export "+r.stderr);
   const ir=JSON.parse(r.stdout);
   assert.ok(ir.supported_targets.includes("pe64-numeric")||
             (ir.opt_in_targets||[]).includes("pe64-numeric"),
     name+" not declared supported as native-num");
   r=run(compiler,["--ir42-native-num",input,pe],work);
   assert.equal(r.status,0,name+" native compile "+r.stderr);
   r=run(compiler,["--general-legacy",input,generalC],work);
   assert.equal(r.status,0,name+" historical General compile "+r.stderr);
   cc.push('cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
      path.join(root,"include")+'" /Fe:"'+generalExe+'" "'+generalC+'" /link /Brepro');
   cc.push("if errorlevel 1 exit /b 61");
   cases.push({name,pe,generalExe,expected});
  }
  cc.push("exit /b 0");
  const compile=path.join(work,"build_oracles.cmd");
  fs.writeFileSync(compile,cc.join("\r\n")+"\r\n");
  const command=run("cmd.exe",["/d","/c",compile],work,34000);
  assert.equal(command.status,0,"independent historical C11 compilation "+
    command.stdout+"\n"+command.stderr);
  const result=[];
  for(const {name,pe,generalExe,expected} of cases){
   const native=run(pe,[],work),legacy=run(generalExe,[],work);
   assert.equal(native.status,0,name+" native failed "+native.stderr);
   assert.equal(legacy.status,0,name+" historical oracle failed "+legacy.stderr);
   assert.equal(normalize(native.stdout),expected,name+" unexpected native stdout");
   assert.equal(normalize(native.stdout),normalize(legacy.stdout),
     name+" native PE differs from historical General");
   result.push({name,pe_bytes:fs.statSync(pe).size,pe_sha256:sha(pe),
    runtime_output_sha256:crypto.createHash("sha256").update(normalize(native.stdout)).digest("hex"),
    parity:true});
  }
  assert.equal(sha(baseline),oldGp,"frozen GP36 EXE modified");
  assert.equal(sha(zip),oldZip,"frozen GP36 ZIP modified");
  const receipt={
   status:"PASS",schema:"N3TIR42-native-num-v1",case_count:programs.length,
   direct_PE64_compiled:programs.length,executed_direct_PE64:programs.length,
   C11_historical_oracles_compiled:programs.length,
   C11_oracles_executed:programs.length,
   cases:result,output_parity_all:true,
   native_compiler_sha256:sha(compiler),
   gp36_sha256:oldGp,gp36_zip_sha256:oldZip,
   only_stack_number_values:true,native_gc:false,native_records:false,
   full_language_native:false,NOD3_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NUMERIC_MATRIX_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] 6 direct SSE2 PE64 vs 6 General C11, all stdout/exit equal; GP36 frozen");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:150});
 }
});
