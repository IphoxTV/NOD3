"use strict";
const{test}=require("node:test");
const assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const build=path.join(root,"build_general","unified");
const original=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const compiler=path.join(build,"nod3c_unified.exe");
const vc=[
"C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"
].find(fs.existsSync);
const run=(file,args,cwd,input=null,timeout=17000)=>cp.spawnSync(file,args,
    {cwd,windowsHide:true,encoding:"utf8",timeout,maxBuffer:300000,...(input===null?{}:{input})});
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("Macro A: same typed IR => native PE64 / C11; strings, functions, I/O, control flow and negative cases",()=>{
 assert.ok(vc,"MSVC x64 not available");
 const initialGP36=sha(original);
 const release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
 const releaseHash=sha(release);
 fs.mkdirSync(build,{recursive:true});
 const cmd=path.join(build,"macro_a_toolchain.cmd");
 fs.writeFileSync(cmd,[
  "@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 40",
  'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
  "exit /b %errorlevel%"].join("\r\n")+"\r\n");
 const boot=run("cmd.exe",["/d","/c",cmd],root,null,35000);
 assert.equal(boot.status,0,"unified compiler bootstrap failed: "+boot.stdout+"\n"+boot.stderr);
 const cases=[
  {name:"strings-and-numeric",source:[
    'fn suffix(x:str)->str{return x+"!";}',
    'fn combine(a:str,b:str)->str{return a+b;}',
    'fn fact(n:int)->int{if(n<=1){return 1;}return n*fact(n-1);}',
    'fn main()->int{',
    ' write_text("memo.txt","old");',
    ' var old:str=read_text("memo.txt");',
    ' write_text("memo.txt","new");',
    ' var newValue:str=read_text("memo.txt");',
    ' var oldSnapshot:str="A";var current:str=oldSnapshot;',
    ' var i:int=0;while(i<150){current=suffix(current);i=i+1;}',
    ' print(old);print(newValue);print(oldSnapshot);',
    ' print(len(current));print(combine(">",oldSnapshot));',
    ' print(fact(6));if(old=="old"){print(1);}else{print(0);}',
    ' if(old!=newValue){print(1);}else{print(0);}',
    ' append_text("memo.txt","Z");print(read_text("memo.txt"));',
    ' return 0;}'
   ].join("\n"),
   stdout:"old\nnew\nA\n151\n>A\n720\n1\n1\nnewZ\n",
   file:"newZ"},
  {name:"bounded-state",source:[
    'fn inc(x:int)->int{return x+1;}',
    'fn main()->int{',
    ' state_save("counter.bin",45);',
    ' var x:int=state_load("counter.bin");',
    ' print(inc(x));',
    ' return 0;}'
   ].join("\n"),stdout:"46\n",binary:45},
  {name:"stdin",source:[
    'fn main()->int{var text:str=read_stdin();print(text);print(len(text));return 0;}'
   ].join("\n"),stdout:"incoming text\n13\n",input:"incoming text"},
  {name:"memory-budget",source:[
    'fn extend(x:str)->str{return x+".";}', 
    'fn main()->int{var s:str="X";var i:int=0;',
    'while(i<12000){s=extend(s);i=i+1;}',
    'print(len(s));return 0;}'
   ].join("\n"),stdout:"",exit:2}
 ];
 const log=[];
 for(const v of cases){
    const where=path.join(build,"gate_"+v.name);
    const native=path.join(where,"native");
    const ctest=path.join(where,"c");
    fs.mkdirSync(native,{recursive:true});
    fs.mkdirSync(ctest,{recursive:true});
    const source=path.join(where,"app.n3");
    const pe=path.join(native,"app.exe");
    const c=path.join(where,"app.c");
    const cexe=path.join(ctest,"app.exe");
    fs.writeFileSync(source,v.source+"\n");
    let r=run(compiler,["--ir36-native",source,pe],where);
    assert.equal(r.status,0,"PE compile "+v.name+" "+r.stderr);
    r=run(compiler,["--ir36-c11",source,c],where);
    assert.equal(r.status,0,"C emit "+v.name+" "+r.stderr);
    const canonical=run(compiler,["--ir36-ir",source],where);
    assert.equal(canonical.status,0,"typed IR export "+v.name+" "+canonical.stderr);
    const contract=JSON.parse(canonical.stdout);
    assert.equal(contract.schema,"N3TIR36-v1");
    assert.equal(contract.semantics,"typed-control-v1");
    assert.equal(contract.memory.budget_bytes,67108864);
    assert.equal(contract.functions.at(-1).name,"main");
    assert.equal(contract.functions.at(-1).returns,"int");
    assert.ok(contract.functions.every(fn=>fn.ops.length>0 && fn.max_stack>=0));
    for(const lit of contract.string_literals){
      assert.equal(Buffer.from(lit.bytes_hex,"hex").length,lit.length,
        "binary literal encoding must be lossless");
    }
    const previousIR=run(original,["--ir36-json",source],where);
    assert.equal(previousIR.status,0,"GP36 baseline IR "+previousIR.stderr);
    const oldIR=JSON.parse(previousIR.stdout);
    assert.equal(contract.functions.length,oldIR.functions.length);
    for(let i=0;i<oldIR.functions.length;i++){
      assert.deepEqual(contract.functions[i].ops.map(op=>op.op),
        oldIR.functions[i].instructions.map(op=>op.op),
        "optimized typed op stream must remain byte-for-byte conceptually identical");
    }
    const referencePE=path.join(where,"original_gp36.exe");
    r=run(original,["--ir36-native",source,referencePE],where);
    assert.equal(r.status,0,"old GP36 native compile "+r.stderr);
    assert.equal(sha(referencePE),sha(pe),"new compiler native output changed");
    const buildcmd=path.join(where,"build_c.cmd");
    fs.writeFileSync(buildcmd,["@echo off",'call "'+vc+'" >NUL',
     "if errorlevel 1 exit /b 41",
     'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+
       path.join(root,"include")+'" /Fe:"'+cexe+'" "'+c+'" /link /Brepro',
     "exit /b %errorlevel%"].join("\r\n")+"\r\n");
    r=run("cmd.exe",["/d","/c",buildcmd],where,null,25000);
    assert.equal(r.status,0,"C build "+v.name+" "+r.stdout+"\n"+r.stderr);
    const left=run(pe,[],native,v.input??null,25000),
          right=run(cexe,[],ctest,v.input??null,25000);
    assert.equal(left.status,v.exit??0,"PE runtime "+v.name+" "+left.stderr);
    assert.equal(right.status,v.exit??0,"C runtime "+v.name+" "+right.stderr);
    const a=left.stdout.replace(/\r\n/g,"\n"),b=right.stdout.replace(/\r\n/g,"\n");
    assert.equal(a,v.stdout,"native output "+v.name);
    assert.equal(b,v.stdout,"C output "+v.name);
    if(v.file){
      assert.equal(fs.readFileSync(path.join(native,"memo.txt"),"utf8"),v.file);
      assert.equal(fs.readFileSync(path.join(ctest,"memo.txt"),"utf8"),v.file);
    }
    if(v.binary!==undefined){
      for(const folder of [native,ctest]){
        const state=fs.readFileSync(path.join(folder,"counter.bin"));
        assert.equal(state.length,8);assert.equal(Number(state.readBigInt64LE()),v.binary);
      }
    }
    if(v.name==="strings-and-numeric"){
      const legacyDir=path.join(where,"general");
      fs.mkdirSync(legacyDir,{recursive:true});
      const gfile=path.join(where,"general.c"),gexe=path.join(legacyDir,"app.exe");
      r=run(compiler,["--general",source,gfile],where);
      assert.equal(r.status,0,"General C11 emit "+r.stderr);
      const gcmd=path.join(where,"build_general.cmd");
      fs.writeFileSync(gcmd,["@echo off",'call "'+vc+'" >NUL',
        "if errorlevel 1 exit /b 42",
        'cl /nologo /O2 /std:c11 /W4 /WX /wd4505 /wd4702 /I"'+
          path.join(root,"include")+'" /Fe:"'+gexe+'" "'+gfile+'" /link /Brepro',
        "exit /b %errorlevel%"].join("\r\n")+"\r\n");
      r=run("cmd.exe",["/d","/c",gcmd],where,null,25000);
      assert.equal(r.status,0,"General C11 bootstrap "+r.stdout+"\n"+r.stderr);
      const general=run(gexe,[],legacyDir);
      assert.equal(general.status,0,"General runtime "+general.stderr);
      assert.equal(general.stdout.replace(/\r\n/g,"\n"),v.stdout,
        "General public semantics differ from typed IR");
      assert.equal(fs.readFileSync(path.join(legacyDir,"memo.txt"),"utf8"),v.file);
      log.push({name:"public-General-C11-parity",general_exe_bytes:fs.statSync(gexe).size,
                common_subset_stdout_and_file_equal:true});
    }
    log.push({name:v.name,canonical_ir_schema:"N3TIR36-v1",
      original_GP36_PE_byte_identical:true,native_bytes:fs.statSync(pe).size,
      c_exe_bytes:fs.statSync(cexe).size,
      native_and_C_stdout_equal:true,native_and_C_side_effect_equal:true,
      exit_code:v.exit??0});
 }
 const failureRoot=path.join(build,"gate_negative");
 fs.mkdirSync(failureRoot,{recursive:true});
 const invalid=path.join(failureRoot,"invalid.n3"),outC=path.join(failureRoot,"invalid.c");
 fs.writeFileSync(invalid,'fn main()->int{let m:map=map();return 0;}\n');
 const rejected=run(compiler,["--ir36-c11",invalid,outC],failureRoot);
 assert.notEqual(rejected.status,0,"native-only unsupported type must fail explicitly");
 assert.ok(!fs.existsSync(outC),"invalid source created C output");
 assert.equal(sha(original),initialGP36,"original GP36 compiler changed");
 assert.equal(sha(release),releaseHash,"GP36 package changed");
 const receipt={status:"PASS",scope:"typed GP36 subset dual backend, NOT full General",cases:log,
  compiler_sha256:sha(compiler),
  baseline_GP36_compiler_sha256:initialGP36,
  baseline_GP36_release_zip_sha256:releaseHash,
  sources_sha256:{
    entry:sha(path.join(root,"src","nod3c_unified_entry.c")),
    emitter:sha(path.join(root,"src","nod3_ir36_c11_emit.h")),
    runtime:sha(path.join(root,"include","nod3_ir36_c11_runtime.h")),
    gate:sha(__filename)},
  gp36_compiler_unchanged:true,gp36_package_unchanged:true,
  unsupported_type_rejected:true,IR_export_version:"N3TIR36-v1",
  original_GP36_native_PE_byte_identical:true,full_General_native:false,production_1_0:"HOLD"};
 fs.writeFileSync(path.join(build,"MACRO_A_DUAL_BACKEND_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
 for(const v of cases)fs.rmSync(path.join(build,"gate_"+v.name),{recursive:true,force:true});
 fs.rmSync(failureRoot,{recursive:true,force:true});
 fs.rmSync(cmd,{force:true});
 for(const name of ["nod3c_unified_entry.obj","nod3_typed_ir.obj"])
   fs.rmSync(path.join(build,name),{force:true});
 console.log("[PASS] Macro A typed IR dual backend: "+JSON.stringify(log));
});
