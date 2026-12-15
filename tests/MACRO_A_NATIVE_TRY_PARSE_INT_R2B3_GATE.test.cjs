"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_try_parse_int_exact.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=24000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR66 strict try_parse_int PE64: 13 cases, signed zero, 2 C11 oracles, no new imports",()=>{
 assert.ok(vc,"MSVC x64 missing");
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b3_parse");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 40",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,30000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compiled=sha(compiler),native=path.join(dir,"native.exe");
  r=run(compiler,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"PE64 compile "+r.stdout+"\n"+r.stderr);
  r=run(native,[],dir);
  assert.equal(r.status,0,"native exe "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  const stdout=norm(r.stdout),lines=stdout.trimEnd().split("\n");
  assert.equal(lines.length,39,"expected 13 three-line map results");
  for(const [i,ok,error]of [[0,"true","nil"],[1,"true","nil"],[2,"true","nil"],[3,"true","nil"],[4,"true","nil"],[5,"false","out_of_range"],[6,"false","out_of_range"],[7,"false","invalid_integer"],[8,"false","invalid_integer"],[9,"false","invalid_integer"],[10,"false","invalid_integer"],[11,"false","invalid_integer"],[12,"true","nil"]]){
   assert.equal(lines[i*3],ok,"case "+i+" ok");
   assert.equal(lines[i*3+2],error,"case "+i+" error");
  }
  assert.equal(lines[1*3+1],"-0","signed zero");
  assert.equal(lines[2*3+1],"42");
  assert.equal(lines[12*3+1],"12");
  const pe=fs.readFileSync(native);
  assert.ok(!pe.includes(Buffer.from("GetLastError\0","ascii")),"pure parser unexpectedly imported file API");
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(compiler,[mode,src,c],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root);
   assert.equal(r.status,0,id+" build "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],dir);
   assert.equal(r.status,0,id+" runtime "+r.stderr);
   assert.equal(norm(r.stdout),stdout,id+" parity");
  }
  const historical=path.join(dir,"historical.exe");
  r=run(compiler,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"historical PE compile "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")));
  assert.equal(sha(compiler),compiled);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B3-try-parse-int-v1",cases:13,
    dual_C11_parity:true,strict_ASCII:true,negative_zero:true,overflow_rejected:true,
    conditional_import_unchanged:true,historical_PE_identical:true,
    compiler_sha256:compiled,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
    source_sha256:sha(src),exe_sha256:sha(native)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_TRY_PARSE_INT_R2B3_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] strict try_parse_int 13 cases, both C11, negative zero, no new import, GP36/old PE frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});