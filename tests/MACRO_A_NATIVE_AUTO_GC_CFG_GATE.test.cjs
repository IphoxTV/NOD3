"use strict";
/* N3TIR59 adversarial CFG-safepoint safety test.
 * False short-circuit labels must be rejected after IR optimization.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",
 windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
test("N3TIR59 independent CFG validation protects nonempty short-circuit joins",()=>{
 assert.ok(vc,"MSVC toolchain required");
 const gpHash=sha(gp),zipHash=sha(zip),ccHash=sha(cc);
 const dir=path.join(build,"macro_a_auto_gc_cfg_gate");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const src=path.join(dir,"bool.n3"),pe=path.join(dir,"auto.exe");
  fs.copyFileSync(path.join(root,"examples","general_ir","native_auto_gc_boolean_join.n3"),src);
  const good=run(cc,["--ir59-native-auto-gc",src,pe],dir,12000);
  assert.equal(good.status,0,"safe auto-GC compilation "+good.stderr);
  const verified=good.stderr.match(/CFG-verified reachable=(\d+)/);
  const joins=good.stderr.match(/unmarked joins=(\d+)/);
  assert.ok(verified&&Number(verified[1])>=3,"no verified safepoint count");
  assert.ok(joins&&Number(joins[1])>=2,"missing unsafe boolean join exclusions");
  const executed=run(pe,[],dir,19000);
  assert.equal(executed.status,0,"nested bool PE runtime "+executed.stderr);
  assert.equal(norm(executed.stdout),"abYES\nalive\nok\ntrue\n",
   "temporary caller argument lost during GC or join semantics differ");
  /* Verify the deliberately smaller fixture remains equivalent to the
   * previously qualified manual tagged emitter and both General C11 modes. */
  const smaller=path.join(dir,"small.n3"),old=path.join(dir,"old.exe");
  fs.writeFileSync(smaller,fs.readFileSync(src,"utf8")
   .replace("88000","12000").replace("3000000","30000000"));
  const oldcc=run(cc,["--ir43-native-tagged",smaller,old],dir);
  assert.equal(oldcc.status,0,oldcc.stderr);
  const oldrun=run(old,[],dir);
  assert.equal(oldrun.status,0,oldrun.stderr);
  assert.equal(norm(oldrun.stdout),"abYES\nalive\nok\ntrue\n");
  const cfiles=[path.join(dir,"ir.c"),path.join(dir,"legacy.c")];
  const exes=[path.join(dir,"ir.exe"),path.join(dir,"legacy.exe")];
  for(let k=0;k<2;k++){
   const c=run(cc,[k===0?"--general-ir":"--general-legacy",
    smaller,cfiles[k]],dir);
   assert.equal(c.status,0,"General C11 emit "+c.stderr);
  }
  const command=(c,e)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
  const cb=path.join(dir,"oracles.cmd");
  fs.writeFileSync(cb,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 42",command(cfiles[0],exes[0]),
   "if errorlevel 1 exit /b 43",command(cfiles[1],exes[1]),
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const cbResult=run("cmd.exe",["/d","/c",cb],root,29000);
  assert.equal(cbResult.status,0,"C11 builds "+cbResult.stdout+"\n"+cbResult.stderr);
  for(const exe of exes){
   const x=run(exe,[],dir,18000);
   assert.equal(x.status,0,"C11 oracle "+x.stderr);
   assert.equal(norm(x.stdout),"abYES\nalive\nok\ntrue\n");
  }
  /* Deliberately mis-mark short-circuit join labels. The compiler must
   * fail BEFORE touching the preexisting destination executable. */
  const clone=path.join(dir,"mutant");fs.mkdirSync(clone,{recursive:true});
  fs.cpSync(path.join(root,"src"),path.join(clone,"src"),{recursive:true});
  fs.cpSync(path.join(root,"include"),path.join(clone,"include"),{recursive:true});
  fs.copyFileSync(path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"),
   path.join(clone,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"));
  const parser=path.join(clone,"src","nod3_ir37_control_core.h");
  let body=fs.readFileSync(parser,"utf8");
  const needle=[
   "static void n3ir37_join(N3IR31Parser*x,int label,int depth){",
   ' if(x->ir->depth!=depth)gp_fail(x->p,"typed boolean CFG stack-depth mismatch");',
   " n3ir31_emit(x,I31_LABEL,0,label,0);",
   "}"
  ].join("\n");
  assert.equal(body.split(needle).length,2,"short-circuit label code changed");
  const tampered=[
   "static void n3ir37_join(N3IR31Parser*x,int label,int depth){",
   ' if(x->ir->depth!=depth)gp_fail(x->p,"typed boolean CFG stack-depth mismatch");',
   " int at=n3ir31_emit(x,I31_LABEL,0,label,0);",
   " if(n3ir59_auto_gc_frontend)x->ir->ops[at].value=1; /* UNSAFE */",
   "}"
  ].join("\n");
  fs.writeFileSync(parser,body.replace(needle,tampered));
  const boot=path.join(clone,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(clone,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const built=run("cmd.exe",["/d","/c",boot],clone,29000);
  assert.equal(built.status,0,"mutant compiler bootstrap "+built.stdout+"\n"+built.stderr);
  const mutant=path.join(clone,"build_general","unified","nod3c_unified.exe");
  const keep=path.join(dir,"sentinel.exe");
  fs.writeFileSync(keep,"SAFE_PREEXISTING_BINARY");
  const bad=run(mutant,["--ir59-native-auto-gc",src,keep],dir,12000);
  assert.equal(bad.status,2,"unsafe CFG joins unexpectedly accepted");
  assert.match(bad.stderr,/unsafe safepoint/i,"no static safepoint rejection");
  assert.equal(fs.readFileSync(keep,"utf8"),"SAFE_PREEXISTING_BINARY",
   "rejected compilation changed preexisting EXE");
  assert.equal(sha(cc),ccHash,"original compiler altered");
  assert.equal(sha(gp),gpHash,"frozen GP36 altered");
  assert.equal(sha(zip),zipHash,"frozen GP36 ZIP altered");
  const receipt={
   status:"PASS",schema:"N3TIR59-CFG-safepoint-negative-mutation-v1",
   full_stress_list_allocations:88000,
   verified_reachable_safepoints:Number(verified[1]),
   short_circuit_joins_skipped:Number(joins[1]),
   nested_caller_temporary_root_survived:true,
   independent_C11_oracles:2,stdout_parity:true,
   mutated_compiler_rejected_unsafe_marker:true,
   failed_compilation_preserved_target:true,
   original_compiler_unchanged:true,
   compiler_sha256:ccHash,gp36_sha256:gpHash,gp36_zip_sha256:zipHash,
   GP36_sha256:gpHash,GP36_zip_sha256:zipHash,
   auto_pe_sha256:sha(pe),
   verifier_sha256:sha(path.join(root,"src","nod3_ir59_safepoint_verify.h")),
   test_sha256:sha(__filename),
   release_1_0:"HOLD",status_auto_gc:"experimental-only"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_AUTO_GC_CFG_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR59 short-circuit nested roots, 88k allocations, "+
   "2 C11 oracles, mutated IR rejected and original GP36 frozen");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});
 }
});
