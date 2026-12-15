"use strict";
/* Macro A N3TIR40 integrated Windows gate. This is a single executable
 * differential test across all 36 public General builtins, extended call
 * arity, function catalogue, else-if and nil/default return. */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const baseline=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const frozenZip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[
 "C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(bin,args,cwd,timeout=25000,input)=>cp.spawnSync(bin,args,{cwd,encoding:"utf8",
 timeout,windowsHide:true,input,maxBuffer:1500000});
const expected=[
 "general unified 40 true","","21","2","33","second","10","8","nil",
 "24 23","Alpha-BETA-Gamma",
 "Alpha;BETA;Gamma;Delta","hello true bcd","first,second","true 5",
 "4 6","9 4.5 2 3","0 false","true 42","false",
 "true abc","abc!","OVER","true ATOM","true","true",
 "stdin-verified","branch-ok","nil","tail","true",""
].join("\n");
test("N3TIR40 36 General builtins, 23 funcs and 24 args: tagged vs historical General",()=>{
 assert.ok(vc,"MSVC x64 required");
 fs.mkdirSync(build,{recursive:true});
 const frozenCompiler=sha(baseline),frozenRelease=sha(frozenZip);
 const work=path.join(build,"macro_a_full_builtins_gate");
 fs.mkdirSync(work,{recursive:true});
 const src=path.join(work,"bridge.n3"),taggedC=path.join(work,"tagged.c"),
       legacyC=path.join(work,"legacy.c"),taggedExe=path.join(work,"tagged.exe"),
       legacyExe=path.join(work,"legacy.exe");
 const cliNames=["print","str","type","list","map","push","get","set","len","has",
   "assert","read_text","write_text","try_read_text","try_write_text",
   "split","join","lower","contains","slice","keys","range","sqrt","abs",
   "floor","ceil","args","file_exists","env","append_text","read_stdin",
   "gc","memory_used","try_parse_int","try_write_text_atomic",
   "try_claim_file_lock"];
 try{
  fs.copyFileSync(path.join(root,"examples","general_ir","full_builtin_bridge.n3"),src);
  const text=fs.readFileSync(src,"utf8");
  assert.equal(cliNames.length,36);
  for(const name of cliNames)
   assert.match(text,new RegExp("\\b"+name+"\\s*\\("),"missing fixture coverage of "+name);
  const bootstrap=path.join(work,"bootstrap.cmd");
  fs.writeFileSync(bootstrap,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bootstrap],root,27000);
  assert.equal(r.status,0,"building unified compiler "+r.stdout+"\n"+r.stderr);
  const help=run(compiler,["--help"],work);
  assert.equal(help.status,0);
  assert.match(help.stdout,/--general-ir/);
  const dumped=run(compiler,["--ir36-ir",src],work);
  assert.equal(dumped.status,0,"export "+dumped.stderr);
  const ir=JSON.parse(dumped.stdout);
  assert.equal(ir.schema,"N3TIR38-v1");
  assert.deepEqual(ir.supported_targets,["general-ir"]);
  assert.equal(ir.functions.length,23);
  assert.equal(ir.main_index,0,"main no longer needs last position for General");
  const ops=ir.functions.flatMap(f=>f.ops);
  const builtinOps=ops.filter(x=>x.op==="builtin");
  const builtinNames=new Set(builtinOps.map(x=>x.builtin));
  for(const name of ["split","join","contains","slice","keys","range",
    "try_read_text","try_write_text","try_write_text_atomic",
    "try_claim_file_lock","try_parse_int","env","args","file_exists","print"])
   assert.ok(builtinNames.has(name),"missing builtin lowering "+name);
  assert.ok(builtinOps.some(x=>x.builtin==="list"&&x.immediate==="24"),
     "24-argument builtin not lowered");
  assert.ok(ops.some(x=>x.op==="call"&&x.immediate==="6"),
     "6-argument user function call not lowered");
  assert.ok(ir.functions.some(fn=>fn.name==="default_nil"&&fn.returns==="nil"));
  assert.ok(ops.some(x=>x.op==="nil-constant"));
  assert.ok(ops.filter(x=>x.op==="jzero").length>=5);
  for(const [mode,dst] of [["--general-ir",taggedC],["--general",legacyC]]){
   r=run(compiler,[mode,src,dst],work);
   assert.equal(r.status,0,"compile "+mode+" "+r.stderr);
  }
  const buildCmd=path.join(work,"targets.cmd");
  const cl=(source,exe)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+source+'" /link /Brepro';
  fs.writeFileSync(buildCmd,["@echo off",'call "'+vc+'" >NUL',
   "if errorlevel 1 exit /b 41",cl(taggedC,taggedExe),
   "if errorlevel 1 exit /b 42",cl(legacyC,legacyExe),"exit /b %errorlevel%"
  ].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",buildCmd],root,35000);
  assert.equal(r.status,0,"MSVC target compilation "+r.stdout+"\n"+r.stderr);
  const outputs=[];
  for(const exe of [taggedExe,legacyExe]){
   const actual=run(exe,[],work,17000,"stdin-verified");
   assert.equal(actual.status,0,"runtime "+exe+" "+actual.stderr);
   outputs.push(norm(actual.stdout));
   assert.equal(outputs.at(-1),expected,"behavior "+path.basename(exe));
   assert.equal(fs.readFileSync(path.join(work,"general_ir_compat.txt"),"utf8"),"ATOM");
  }
  assert.equal(outputs[0],outputs[1],"dual General backends must match");
  for(const mode of ["--ir36-native","--ir36-c11"]){
   const dst=path.join(work,mode.includes("native")?"frozen.exe":"frozen.c");
   const protection="PRESERVED";
   fs.writeFileSync(dst,protection);
   const invalid=run(compiler,[mode,src,dst],work);
   assert.notEqual(invalid.status,0,"unsupported native ABI silently accepted "+mode);
   assert.equal(fs.readFileSync(dst,"utf8"),protection,
    "backend corrupted existing destination on rejected source");
  }
  /* A scalar-only program with 20 distinct string literals must be
   * accepted by General-IR but rejected by PE64's frozen 16-literal ABI.
   * Neither native rejection nor diagnostic export may overwrite output. */
  const many=path.join(work,"twenty_literals.n3");
  fs.writeFileSync(many,"fn main()->int{"+
   Array.from({length:20},(_,i)=>'print("literal_'+i+'");').join("")+
   "return 0;}\n");
  const manyIrRun=run(compiler,["--ir36-ir",many],work);
  assert.equal(manyIrRun.status,0,"extended literal IR "+manyIrRun.stderr);
  const manyIr=JSON.parse(manyIrRun.stdout);
  assert.equal(manyIr.string_literals.length,20);
  assert.deepEqual(manyIr.supported_targets,["general-ir"]);
  const manyC=path.join(work,"twenty_literals.c");
  r=run(compiler,["--general-ir",many,manyC],work);
  assert.equal(r.status,0,"General-IR extended literal emission "+r.stderr);
  const nativePreserved=path.join(work,"literals_preserved.exe");
  fs.writeFileSync(nativePreserved,"DO_NOT_TOUCH");
  const oldCap=run(compiler,["--ir36-native",many,nativePreserved],work);
  assert.notEqual(oldCap.status,0,"native accepted 20 text literals");
  assert.equal(fs.readFileSync(nativePreserved,"utf8"),"DO_NOT_TOUCH");
  const malformed=[
   ["argc","fn main()->int{let a:list=split(\"one\");return 0;}"],
   ["container","fn main()->int{let a:int=5;let x:list=keys(a);return 0;}"],
   ["numeric","fn main()->int{let x:num=sqrt(\"bad\");return 0;}"],
   ["nested-call","fn main()->int{print(try_write_text_atomic(\"a\"));return 0;}"],
   ["bad-return","fn main()->int{return;}"]
  ];
  for(const [name,sourceCode] of malformed){
   const bad=path.join(work,"invalid_"+name+".n3"),
    dst=path.join(work,"invalid_"+name+".c");
   fs.writeFileSync(bad,sourceCode+"\n");
   const invalid=run(compiler,["--general-ir",bad,dst],work);
   assert.notEqual(invalid.status,0,"invalid input accepted: "+name);
   assert.ok(!fs.existsSync(dst),"invalid input created source: "+name);
  }
  assert.equal(sha(baseline),frozenCompiler);
  assert.equal(sha(frozenZip),frozenRelease);
  const receipt={
    status:"PASS",schema:ir.schema,optimized_ir_ops:ops.length,
    builtin_catalogue:cliNames,builtins_tested:cliNames.length,
    builtin_opcodes_used:[...builtinNames].sort(),
    function_count:ir.functions.length,user_call_arity:6,builtin_call_arity:24,
    general_main_first:true,implicit_nil_return:true,
    else_if:true,multi_print:true,file_IO:true,stdin:true,
    extended_literal_capacity_probed:20,frozen_native_literal_capacity:16,
    compiler_sha256:sha(compiler),source_sha256:sha(src),
    outputs_identical:true,actual_stdout:outputs[0],
    blocked_native_targets:["--ir36-native","--ir36-c11"],
    malformed_inputs:malformed.map(x=>x[0]),
    frozen_gp36_sha256:frozenCompiler,frozen_zip_sha256:frozenRelease,
    modified_sources:{
      core:sha(path.join(root,"src","nod3_ir37_control_core.h")),
      emitter:sha(path.join(root,"src","nod3_ir37_general_emit.h")),
      dispatch:sha(path.join(root,"src","nod3_ir36_c11_emit.h")),
      gate:sha(__filename)
    },
    full_General_parser_unified:false,tagged_PE64:false,release_1_0:"HOLD"
  };
  fs.writeFileSync(path.join(build,"MACRO_A_FULL_BUILTIN_GATE.json"),
     JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] all 36 public General builtins; 23 funcs, 24 args, two C11 runtimes; "+
      ops.length+" IR ops; GP36 preserved");
 }finally{
  fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:120});
  for(const item of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,item),{force:true});
 }
});
