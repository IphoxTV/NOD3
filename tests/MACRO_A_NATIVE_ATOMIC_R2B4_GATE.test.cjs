"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_atomic_roundtrip.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=22000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR71 native atomic file replacement and negative preservation vs dual General C11",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b4_atomic");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,30000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native compile "+r.stdout+"\n"+r.stderr);
  const golden="true\n3\nnil\ntrue\n5\nnil\nE🙂\nfalse\ntemp_open_failed\ntrue\nfalse\ninvalid_path\ntrue\nE🙂\n";
  const evaluate=(exe,who)=>{
   const wd=path.join(dir,who);fs.mkdirSync(wd,{recursive:true});
   fs.writeFileSync(path.join(wd,"value.txt"),"ORIGINAL DATA");
   let rr=run(exe,[],wd,18000);
   assert.equal(rr.status,0,who+" runtime "+rr.status+" "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
   assert.equal(norm(rr.stdout),golden,who+" stdout");
   assert.equal(fs.readFileSync(path.join(wd,"value.txt"),"utf8"),"E🙂",who+" exact replacement");
   assert.ok(!fs.existsSync(path.join(wd,"no_parent")),"unwanted parent created");
   const extras=fs.readdirSync(wd).filter(x=>x.includes(".nod3tmp."));
   assert.deepEqual(extras,[],who+" temp file leaked");
  };
  evaluate(native,"native");
  const pe=fs.readFileSync(native);
  for(const s of ["GetLastError","GetCurrentProcessId","FlushFileBuffers"])
   assert.ok(pe.includes(Buffer.from(s+"\0","ascii")),s+" not imported");
  assert.ok(!pe.includes(Buffer.from("Sleep\0","ascii")),"lock-only import leaked");
  for(const [mode,who] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,who+".c"),exe=path.join(dir,who+".exe"),bat=path.join(dir,who+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,who+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,23000);
   assert.equal(r.status,0,who+" C11 compile "+r.stdout+"\n"+r.stderr);
   evaluate(exe,who);
  }
  const historical=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"old tagged compile "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"old PE changed");
  assert.equal(sha(cc),compilerHash);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B4-atomic-file-v1",
   create_and_replace:true,staged_file_exclusive:true,flush_before_rename:true,
   negative_filesystem_paths_preserve_target:true,clean_staging:true,dual_general_C11:true,
   conditional_imports:true,historical_PE_identical:true,
   compiler_sha256:compilerHash,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,
   source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ATOMIC_R2B4_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR71 atomically replaced real file, no temp leaked, C11 dual parity, historical GP36");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:170});}
});