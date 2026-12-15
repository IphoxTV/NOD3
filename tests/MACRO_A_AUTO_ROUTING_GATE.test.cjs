"use strict";
/* Macro A: explicit routing toward shared General IR without changing
 * the historical --general entrypoint. Auto must select shared IR for
 * graph+record programs and fall back to legacy for >32 functions.
 * All generated outputs and graph inputs stay in temporary workspace. */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",
 windowsHide:true,timeout,maxBuffer:2000000});
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("N3TIR41 General-auto: explicit shared IR selection, legacy fallback, invalid-output preservation",()=>{
 assert.ok(vc,"MSVC x64 Developer tools required");
 const oldGp=sha(gp36),oldZip=sha(zip);
 fs.mkdirSync(build,{recursive:true});
 const work=path.join(build,"macro_a_auto_route_gate");
 fs.mkdirSync(work,{recursive:true});
 try{
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,28000);
  assert.equal(r.status,0,"compiler MSVC bootstrap "+r.stdout+"\n"+r.stderr);
  r=run(compiler,["--help"],work);
  assert.equal(r.status,0);
  assert.match(r.stdout,/--general-auto/);
  assert.match(r.stdout,/--general-legacy/);
  assert.match(r.stdout,/N3TIR36\/38\/39\/41/);
  fs.mkdirSync(path.join(work,"graphs"),{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general","graphs","parabola.n3"),
    path.join(work,"graphs","parabola.n3"));
  const graph=path.join(work,"graph_bridge.n3");
  fs.copyFileSync(path.join(root,"examples","general","graph_bridge.n3"),graph);
  const autoGraph=path.join(work,"auto_graph.c");
  const strictGraph=path.join(work,"strict_graph.c");
  r=run(compiler,["--general-auto",graph,autoGraph],work);
  assert.equal(r.status,0,"auto selected IR "+r.stdout+"\n"+r.stderr);
  assert.match(r.stderr,/backend=shared-ir/);
  assert.doesNotMatch(r.stderr,/backend=legacy-general/);
  r=run(compiler,["--general-ir",graph,strictGraph],work);
  assert.equal(r.status,0,"strict IR graph "+r.stderr);
  assert.equal(sha(autoGraph),sha(strictGraph),"auto IR C must equal strict IR C");

  const fallback=path.join(work,"fallback.n3");
  const helpers=Array.from({length:33},(_,i)=>
     "fn fn_"+i+"() -> int { return "+i+"; }");
  const source=["fn main() -> int { print(\"fallback-legacy\"); return 0; }",
    ...helpers,""].join("\n");
  fs.writeFileSync(fallback,source);
  const autoFallback=path.join(work,"auto_fallback.c"),
    oracleFallback=path.join(work,"oracle_fallback.c");
  const irRefused=path.join(work,"unavailable.c");
  fs.writeFileSync(irRefused,"DO-NOT-OVERWRITE");
  r=run(compiler,["--general-ir",fallback,irRefused],work);
  assert.notEqual(r.status,0,"strict IR should reject >32 functions");
  assert.equal(fs.readFileSync(irRefused,"utf8"),"DO-NOT-OVERWRITE");
  r=run(compiler,["--general-auto",fallback,autoFallback],work);
  assert.equal(r.status,0,"fallback should compile "+r.stdout+"\n"+r.stderr);
  assert.match(r.stderr,/backend=legacy-general \(fallback\)/);
  assert.match(r.stderr,/IR rejected:/);
  r=run(compiler,["--general-legacy",fallback,oracleFallback],work);
  assert.equal(r.status,0,"historical oracle alias "+r.stdout+"\n"+r.stderr);
  assert.equal(sha(autoFallback),sha(oracleFallback),
    "fallback C must equal explicit historical General output");

  const compile=path.join(work,"compile.cmd");
  const outGraph=path.join(work,"graph.exe"),outFallback=path.join(work,"fallback.exe");
  const cl=(c,exe)=>'cl /nologo /Od /std:c11 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /wd4505 /wd4702 /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
  fs.writeFileSync(compile,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 44",cl(autoGraph,outGraph),
    "if errorlevel 1 exit /b 45",cl(autoFallback,outFallback),
    "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",compile],root,28000);
  assert.equal(r.status,0,"compiled auto targets "+r.stdout+"\n"+r.stderr);
  const graphRun=run(outGraph,[],work,13000);
  assert.equal(graphRun.status,0,graphRun.stderr);
  assert.match(graphRun.stdout,/2 16 true/);
  const fallbackRun=run(outFallback,[],work,13000);
  assert.equal(fallbackRun.status,0,fallbackRun.stderr);
  assert.equal(fallbackRun.stdout.trim(),"fallback-legacy");

  const invalid=path.join(work,"invalid.n3");
  fs.writeFileSync(invalid,'fn main() -> int { return "invalid-return"; }\n');
  const untouched=path.join(work,"protected.c");
  fs.writeFileSync(untouched,"EXISTING GENERATED C DATA");
  r=run(compiler,["--general-auto",invalid,untouched],work);
  assert.notEqual(r.status,0,"invalid source must be rejected by both parsers");
  assert.match(r.stderr,/backend=legacy-general \(fallback\)/);
  assert.equal(fs.readFileSync(untouched,"utf8"),"EXISTING GENERATED C DATA");
  assert.equal(sha(gp36),oldGp);
  assert.equal(sha(zip),oldZip);
  const receipt={
   status:"PASS",compiler_sha256:sha(compiler),routes:[
    {source:"graph_bridge",backend:"shared-ir",C11_hash_identical_to_strict:true,execution:true},
    {source:"fallback",backend:"legacy-general",reason:"more than 32 functions",
     C11_hash_identical_to_explicit_legacy:true,execution:true},
    {source:"invalid",result:"rejected by both",existing_output_preserved:true}
   ],
   safe_default_legacy_untouched:true,graph_backend:"preexisting shared numerical emitter",
   gp36_sha256:oldGp,gp36_zip_sha256:oldZip,
   compiled_executables:2,full_parser_migration:false,NOD3_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_AUTO_ROUTING_GATE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] --general-auto shared IR + explicit legacy fallback; "+
    "3 source classes, two executable checks, existing outputs preserved");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:110});
  for(const item of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,item),{force:true});
 }
});
