"use strict";
/* R1.2 integrated gate: malicious intermediate IR, real PE, preserved
 * output, original compiler and frozen GP36. No default backend writes. */
const {test}=require("node:test"), assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."), build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const bootstrap=(dir,rootToBuild)=>{
 const batch=path.join(dir,"boot.cmd");
 fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
 'call "'+path.join(rootToBuild,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
 return run("cmd.exe",["/d","/c",batch],rootToBuild,30000);
};
test("R1.2 native auto GC: malformed stack IR rejected and old outputs untouched",()=>{
 assert.ok(vc,"MSVC tools required");
 const gpHash=sha(gp),zipHash=sha(zip);
 const dir=path.join(build,"macro_a_native_r12_gate");fs.mkdirSync(dir,{recursive:true});
 try{
  let r=bootstrap(dir,root);
  assert.equal(r.status,0,"original compiler bootstrap failed: "+r.stdout+"\n"+r.stderr);
  const ccHash=sha(cc);
  const src=path.join(root,"examples","general_ir","native_auto_gc_boolean_join.n3");
  const valid=path.join(dir,"auto.exe");
  r=run(cc,["--ir59-native-auto-gc",src,valid],dir);
  assert.equal(r.status,0,"valid auto-GC compile failed "+r.stderr);
  r=run(valid,[],dir);
  assert.equal(r.status,0,"valid auto-GC runtime failed "+r.stderr);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),"abYES\nalive\nok\ntrue\n");

  // Mutate an isolated frontend to inject a binary op with ONE operand;
  // the previous delta-only verifier would silently accept this.
  const clone=path.join(dir,"mutant");fs.mkdirSync(clone,{recursive:true});
  fs.cpSync(path.join(root,"src"),path.join(clone,"src"),{recursive:true});
  fs.cpSync(path.join(root,"include"),path.join(clone,"include"),{recursive:true});
  fs.copyFileSync(path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"),
    path.join(clone,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"));
  const parser=path.join(clone,"src","nod3_ir37_control_core.h");
  let body=fs.readFileSync(parser,"utf8");
  const needle="if(n3ir59_auto_gc_frontend)x->ir->ops[at].value=1;";
  assert.equal(body.split(needle).length,2,"IR marker changed: review test");
  body=body.replace(needle,
    "if(n3ir59_auto_gc_frontend){x->ir->ops[at].value=1;"+
    "if(x->ir->count==1){n3ir31_emit(x,I31_CONST,T_INT,0,1);"+
    "n3ir31_emit(x,I31_ADD,T_INT,0,0);}}");
  fs.writeFileSync(parser,body);
  r=bootstrap(clone,clone);
  assert.equal(r.status,0,"mutant compiler failed: "+r.stdout+"\n"+r.stderr);
  const mutant=path.join(clone,"build_general","unified","nod3c_unified.exe");
  const sentinel=path.join(dir,"existing.exe");
  fs.writeFileSync(sentinel,"DO_NOT_OVERWRITE");
  r=run(mutant,["--ir59-native-auto-gc",src,sentinel],dir);
  assert.equal(r.status,2,"unsafe IR not rejected: "+r.stderr);
  assert.match(r.stderr,/operand underflow/i);
  assert.equal(fs.readFileSync(sentinel,"utf8"),"DO_NOT_OVERWRITE");
  assert.equal(sha(cc),ccHash);
  assert.equal(sha(gp),gpHash);
  assert.equal(sha(zip),zipHash);
  console.log("[PASS] R1.2 native PE, one-operand ADD rejected before output, original compiler and GP36 unchanged");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});
