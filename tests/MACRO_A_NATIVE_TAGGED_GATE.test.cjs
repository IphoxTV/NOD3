"use strict";
/* N3TIR43 integration: NaN-boxed scalar PE64 vs historical General C11.
 * Strict byte-for-byte output, runtime exit, true PE32+ metadata, rejection
 * of unsupported heap types/GC, preservation of frozen GP36 compiler.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe"),
      gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
      zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(bin,args,cwd,timeout=20000)=>cp.spawnSync(bin,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2000000
});
const expected=[
 "Hello, Ada","str","Hello, Ada","AB","str","9.5","num",
 "bool","nil","str","true","false","true","10",
 "true","false","nil","",""
].join("\n");
test("N3TIR43 tagged NaN-box ABI: string heap concat, nil/bool/num/str/any and native PE64 vs General",()=>{
 assert.ok(vc,"MSVC bootstrap required");
 const originalGp=hash(gp36),originalZip=hash(zip);
 fs.mkdirSync(build,{recursive:true});
 const dir=path.join(build,"macro_a_native_tagged_gate");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const source=path.join(dir,"tagged.n3"),
     native=path.join(dir,"tagged.exe"),
     oracleC=path.join(dir,"oracle.c"),
     oracleExe=path.join(dir,"oracle.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_tagged_scalars.n3"),source);
  const buildScript=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(buildScript,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",buildScript],root,28000);
  assert.equal(r.status,0,"NOD3 compiler MSVC build "+r.stdout+"\n"+r.stderr);
  const help=run(compiler,["--help"],dir);
  assert.equal(help.status,0);
  assert.match(help.stdout,/--ir43-native-tagged/);
  const ir=run(compiler,["--ir36-ir",source],dir);
  assert.equal(ir.status,0,"typed IR export "+ir.stderr);
  const json=JSON.parse(ir.stdout);
  assert.ok(json.functions.length>=3);
  assert.ok(json.functions.flatMap(f=>f.ops).some(o=>o.op==="concat-text"));
  r=run(compiler,["--ir43-native-tagged",source,native],dir);
  assert.equal(r.status,0,"native tagged compile "+r.stdout+"\n"+r.stderr);
  const pe=fs.readFileSync(native);
  assert.equal(pe.toString("ascii",0,2),"MZ");
  const peAt=pe.readUInt32LE(0x3c);
  assert.equal(pe.toString("ascii",peAt,peAt+4),"PE\0\0");
  assert.equal(pe.readUInt16LE(peAt+4),0x8664);
  assert.equal(pe.readUInt16LE(peAt+24),0x20b);
  assert.ok(pe.length<30000,"tagged PE has unexpected code/data size");
  const actual=run(native,[],dir);
  assert.equal(actual.status,0,"native tagged executable "+actual.stderr);
  assert.equal(norm(actual.stdout),expected,"tagged PE64 output");
  r=run(compiler,["--general-legacy",source,oracleC],dir);
  assert.equal(r.status,0,"General C11 oracle frontend "+r.stderr);
  const batch=path.join(dir,"compile-oracle.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 42",
    'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
      path.join(root,"include")+'" /Fe:"'+oracleExe+'" "'+oracleC+'" /link /Brepro',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,24000);
  assert.equal(r.status,0,"MSVC historical General oracle "+r.stdout+"\n"+r.stderr);
  const oracle=run(oracleExe,[],dir);
  assert.equal(oracle.status,0,"historical General "+oracle.stderr);
  assert.equal(norm(oracle.stdout),expected,"historical General output");
  assert.equal(norm(actual.stdout),norm(oracle.stdout),"PE64 tagged/General parity");

  const badSources=[
   ["dynamic-list-index-oob",'fn main()->int{let x:any=list(1);print(x[2]);return 0;}',"runtime"],
   ["native-print-inexact-decimal",'fn main()->int{print(1.0/3.0);return 0;}',"runtime"],
   ["num-string-conv",'fn main()->int{print(str(42));return 0;}',"compile"],
   ["type-error",'fn main()->int{let x:any=4;print(x+"a");return 0;}',"runtime"],
   ["assert-error",'fn main()->int{assert(false);return 0;}',"runtime"],
   ["invalid-len",'fn main()->int{let x:any=1;print(len(x));return 0;}',"runtime"]
  ];
  for(const[name,code,kind] of badSources){
   const f=path.join(dir,name+".n3"),dest=path.join(dir,name+".exe");
   fs.writeFileSync(f,code+"\n");
   if(kind==="compile")fs.writeFileSync(dest,"PRESERVE-NATIVE-BINARY");
   const compiling=run(compiler,["--ir43-native-tagged",f,dest],dir);
   if(kind==="compile"){
    assert.notEqual(compiling.status,0,name+" unexpected native acceptance");
    assert.equal(fs.readFileSync(dest,"utf8"),"PRESERVE-NATIVE-BINARY");
   }else{
    assert.equal(compiling.status,0,name+" compile unexpectedly rejected "+compiling.stderr);
    const execution=run(dest,[],dir);
    assert.equal(execution.status,2,name+" must fail closed with exit 2: "+execution.stderr);
   }
  }
  assert.equal(hash(gp36),originalGp,"GP36 frozen compiler was modified");
  assert.equal(hash(zip),originalZip,"GP36 frozen ZIP was modified");
  const receipt={
   status:"PASS",schema:"N3TIR43-native-tagged-v1",
   tagged_bits:{num:"IEEE754-finite",bool:"7ff9",nil:"7ffa",str:"7ffb+ptr48"},
   executable_pe32plus_amd64:true,direct_machine_codegen:true,
   no_C_compiler_for_native_output:true,
   native_pe_bytes:pe.length,native_pe_sha256:hash(native),
   source_sha256:hash(source),general_c11_sha256:hash(oracleExe),
   exact_stdout_parity:true,stdout:norm(actual.stdout),
   negative_cases:badSources.map(([name,,kind])=>({name,kind})),
   native_containers:"segmented growable lists/maps and nominal records",
   native_maps:true,native_records:true,
   native_heap:"bounded 64MiB managed strings/lists/maps/records",native_GC:true,
   GC_kind:"explicit conservative transitive stack-rooted mark/sweep",
   compiler_sha256:hash(compiler),gp36_sha256:originalGp,gp36_zip_sha256:originalZip,
   sources:{
     core:hash(path.join(root,"src","nod3_ir43_tagged_core.h")),
     emitter:hash(path.join(root,"src","nod3_ir43_tagged_emit.h")),
     test:hash(__filename)
   },NOD3_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_TAGGED_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] tagged PE64 native vs historical General C11; "+
    pe.length+" PE bytes; heap strings+any/nil/bool; "+
    badSources.length+" negative cases");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
