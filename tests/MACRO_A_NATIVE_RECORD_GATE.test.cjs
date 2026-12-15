"use strict";
/* N3TIR47: native nominal records, runtime field type checks and transitive
 * GC through record/list/map cycles. Actual PE64 and two General C11 oracles.
 * Frozen GP36 compiler/ZIP must not change.
 */
const{test}=require("node:test"),assert=require("node:assert/strict");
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
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{
 cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:2400000
});
const expected=[
 "<Person>","Person","Ada","29","30","safe",
 "<Other>","8","B","12","false","B",
 "Ada","Ada","true","true","Ada","true","30","Other",""
].join("\n");
test("N3TIR47: nominal records in native PE64, GC across records/lists/maps/cycles, C11 parity",()=>{
 assert.ok(vc,"MSVC is needed to rebuild NOD3 and compile the independent C11 oracles");
 const gpHash=sha(gp36),zipHash=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_native_record_gate");fs.mkdirSync(work,{recursive:true});
 try{
  const source=path.join(work,"nominal_records.n3"),
   native=path.join(work,"records.exe"),
   irC=path.join(work,"general_ir.c"),legacyC=path.join(work,"general_legacy.c"),
   irExe=path.join(work,"general_ir.exe"),legacyExe=path.join(work,"general_legacy.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_nominal_record_gc.n3"),source);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,30000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const ir=run(compiler,["--ir36-ir",source],work);
  assert.equal(ir.status,0,"typed canonical IR "+ir.stderr);
  const tree=JSON.parse(ir.stdout);
  assert.equal(tree.schema,"N3TIR39-v1");
  assert.deepEqual(tree.record_types.map(x=>x.name),["Person","Envelope","Other"]);
  assert.ok((tree.opt_in_targets||[]).includes("pe64-tagged"),
    "record native PE opt-in target missing");
  assert.ok(tree.runtime_profiles.pe64_tagged.objects.includes("records"));
  assert.equal(tree.runtime_profiles.pe64_tagged.gc_reachability,
    "transitive-list-map-record-segments");
  const ops=tree.functions.flatMap(fn=>fn.ops);
  for(const name of ["record-new","record-get","record-set","root-clear","builtin"])
   assert.ok(ops.some(x=>x.op===name),"missing shared-IR opcode: "+name);
  r=run(compiler,["--ir43-native-tagged",source,native],work);
  assert.equal(r.status,0,"native PE record emit "+r.stdout+"\n"+r.stderr);
  const batchPE=path.join(work,"record_from_batch.exe");
  r=run("cmd.exe",["/d","/c",
    path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_TAGGED_PE_WINDOWS.bat"),source,batchPE],work,17000);
  assert.equal(r.status,0,"direct PE batch build "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(batchPE),sha(native),"batch vs CLI native records differ");
  const binary=fs.readFileSync(native);
  assert.equal(binary.toString("ascii",0,2),"MZ");
  const at=binary.readUInt32LE(0x3c);
  assert.equal(binary.toString("ascii",at,at+4),"PE\0\0");
  assert.equal(binary.readUInt16LE(at+4),0x8664);
  assert.ok(binary.includes(Buffer.from("HeapFree\0","ascii")));
  assert.ok(binary.length<75000,"native record PE unusually large");
  const direct=run(native,[],work,18000);
  assert.equal(direct.status,0,"native record execution "+direct.stderr);
  assert.equal(norm(direct.stdout),expected,"native record output");
  for(const[mode,dest]of [["--general-ir",irC],["--general-legacy",legacyC]]){
   r=run(compiler,[mode,source,dest],work);
   assert.equal(r.status,0,mode+" C11 generation "+r.stderr);
  }
  const cl=(src,dest)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+dest+'" "'+src+'" /link /Brepro';
  const batch=path.join(work,"oracles.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",cl(irC,irExe),
   "if errorlevel 1 exit /b 43",cl(legacyC,legacyExe),
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,30000);
  assert.equal(r.status,0,"C11 compile "+r.stdout+"\n"+r.stderr);
  for(const exe of [irExe,legacyExe]){
   const result=run(exe,[],work,17000);
   assert.equal(result.status,0,exe+" exited "+result.stderr);
   assert.equal(norm(result.stdout),expected,exe+" stdout differs from native");
  }
  /* Additional existing N3TIR39 compatibility fixture, exercising scoped
   * root clears and repeated explicit gc() from the historical gate. */
  const older=path.join(root,"examples","general_ir","records_and_gc.n3");
  const olderPE=path.join(work,"records_and_gc_native.exe");
  r=run(compiler,["--ir43-native-tagged",older,olderPE],work);
  assert.equal(r.status,0,"historical record fixture native compile "+r.stderr);
  const olderResult=run(olderPE,[],work);
  const olderExpected=["Ada","Temp","10","29","30","Ada","30",
    "two","nil","Person","Bundle","30","3","5",""].join("\n");
  assert.equal(olderResult.status,0,"historical records native exit "+olderResult.stderr);
  assert.equal(norm(olderResult.stdout),olderExpected,
   "N3TIR39 legacy record fixture native execution changed");
  const failures=[
   ["nominal_compile",'type A{age:int;} type B{age:int;} fn main()->int{let x:A=B(4);return 0;}',"compile"],
   ["field_missing_compile",'type A{age:int;} fn main()->int{let x:A=A(4);print(x.missing);return 0;}',"compile"],
   ["field_value_compile",'type A{age:int;} fn main()->int{let x:A=A(4);x.age="wrong";return 0;}',"compile"],
   ["constructor_arity",'type A{age:int;} fn main()->int{let x:A=A();return 0;}',"compile"],
   ["dynamic_nominal",'type A{age:int;} type B{age:int;} fn take(p:A)->int{return p.age;} fn main()->int{let x:any=B(7);print(take(x));return 0;}',"runtime"],
   ["dynamic_field_type",'type A{age:int;} fn main()->int{let x:A=A(4);let z:any="bad";x.age=z;return 0;}',"runtime"],
   ["dynamic_field_missing",'type A{age:int;} fn main()->int{let x:any=A(4);print(x.name);return 0;}',"runtime"],
   ["dynamic_constructor_type",'type A{age:int;} fn main()->int{let z:any="bad";let x:A=A(z);return 0;}',"runtime"],
   ["dynamic_nested_nominal",'type A{age:int;} type B{age:int;} type Box{owner:A;} fn main()->int{let z:any=B(7);let b:Box=Box(z);return 0;}',"runtime"],
   ["unsupported_split",'fn main()->int{print(split("ab","b"));return 0;}',"compile"]
  ];
  for(const[name,code,kind] of failures){
   const input=path.join(work,"invalid_"+name+".n3"),
     target=path.join(work,"invalid_"+name+".exe");
   fs.writeFileSync(input,code+"\n");
   if(kind==="compile")fs.writeFileSync(target,"KEEP-EXISTING-PE");
   const built=run(compiler,["--ir43-native-tagged",input,target],work,12000);
   if(kind==="compile"){
    assert.notEqual(built.status,0,name+" unexpectedly accepted");
    assert.equal(fs.readFileSync(target,"utf8"),"KEEP-EXISTING-PE");
   }else{
    assert.equal(built.status,0,name+" native compile "+built.stderr);
    const out=run(target,[],work,11000);
    assert.equal(out.status,2,name+" expected exit2: "+out.status+" "+out.stderr);
   }
  }
  assert.equal(sha(gp36),gpHash,"frozen GP36 compiler changed");
  assert.equal(sha(zip),zipHash,"frozen GP36 ZIP changed");
  const receipt={
   status:"PASS",schema:"N3TIR47-native-nominal-record-v1",
   target:"pe64-tagged",data_model:"NaN-boxed record tag 7ffe, header nominal-id bits 32..39",
   field_types_checked:true,constructor_arity_checked:true,
   nominal_calls_checked:true,nominal_returns_checked:true,
   record_identity_and_alias:true,record_display_and_type:true,
   gc:"conservative explicit fixpoint across list/map/record fields",
   cycles_preserved:true,reclaim_verified:true,
   native_executed:true,additional_N3TIR39_fixture_executed:true,
   linker_free_batch_byte_identical:true,
   independent_general_C11_executables:2,
   stdout_parity:true,stdout:expected,native_pe_bytes:binary.length,
   native_pe_sha256:sha(native),compiler_sha256:sha(compiler),
   negative_cases:failures.map(([name,,kind])=>({name,kind})),
   frozen_GP36_sha256:gpHash,frozen_GP36_ZIP_sha256:zipHash,
   limitations:["no automatic GC","segmented list/map growth uses linear traversal",
     "no graph/I/O native complete","no production PE hardening"],
   NOD3_1_0:"HOLD",
   source_hashes:{
    record:sha(path.join(root,"src","nod3_ir47_record.h")),
    gc:sha(path.join(root,"src","nod3_ir45_gc.h")),
    emitter:sha(path.join(root,"src","nod3_ir43_tagged_emit.h")),
    test:sha(__filename)
   }
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_RECORD_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR47 PE64 nominal records; 2 General oracles, "+
   failures.length+" negative cases; GC and frozen GP36");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:130});
  for(const obj of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,obj),{force:true});
 }
});
