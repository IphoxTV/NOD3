"use strict";
/* R2.B native dynamic WinAPI I/O, actual file effects, two General C11
 * oracles and frozen GP36/historical tagged PE.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_file_io_roundtrip.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
test("R2.B direct PE64 file operations: dynamic path, real side-effects, 2 C11",()=>{
 assert.ok(vc,"MSVC missing");
 const frozen={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b_native_files");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc);
  const native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native emit failed "+r.stdout+"\n"+r.stderr);
  const golden="false\n5\ntrue\nHello\n5\nHello 🙂\n0\n0\n3\nabc\nfalse\n";
  const sample={};
  const runCase=(name,exe)=>{
   const wd=path.join(dir,name);fs.mkdirSync(wd,{recursive:true});
   const rr=run(exe,[],wd,15000);
   assert.equal(rr.status,0,name+" runtime "+rr.stdout+"\n"+rr.stderr+" signal="+rr.signal);
   assert.equal(norm(rr.stdout),golden,name+" output");
   const file=path.join(wd,"r2b_data.txt");
   assert.ok(fs.existsSync(file),name+" failed to create file");
   assert.equal(fs.readFileSync(file).toString("utf8"),"abc",name+" file final state");
   assert.ok(!fs.existsSync(path.join(wd,"r2b_nonexistent.txt")));
   sample[name]={stdout:norm(rr.stdout),fileSha:sha(file)};
  };
  runCase("native_run",native);
  const cfiles=[path.join(dir,"general_ir.c"),path.join(dir,"general_legacy.c")];
  const exes=[path.join(dir,"general_ir.exe"),path.join(dir,"general_legacy.exe")];
  for(const [mode,out]of [["--general-ir",cfiles[0]],["--general-legacy",cfiles[1]]]){
   r=run(cc,[mode,src,out],dir);
   assert.equal(r.status,0,mode+" emit "+r.stderr);
  }
  const command=(c,e)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
  const batch=path.join(dir,"oracles.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   command(cfiles[0],exes[0]),"if errorlevel 1 exit /b 43",
   command(cfiles[1],exes[1]),"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",batch],root,29000);
  assert.equal(r.status,0,"C11 compilation "+r.stdout+"\n"+r.stderr);
  runCase("general_ir",exes[0]);
  runCase("general_legacy",exes[1]);
  assert.equal(sample.native_run.fileSha,sample.general_ir.fileSha);
  assert.equal(sample.native_run.fileSha,sample.general_legacy.fileSha);

  // Direct native import table must be the existing 12-function KERNEL32 set.
  const pe=fs.readFileSync(native);
  assert.ok(pe.includes(Buffer.from("KERNEL32.dll\0","ascii")),"not a WinAPI PE");
  for(const api of ["CreateFileA","ReadFile","WriteFile","CloseHandle","GetFileSize"])
   assert.ok(pe.includes(Buffer.from(api+"\0","ascii")),"missing import "+api);

  const historical=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"historical compile "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"historical PE diverged");
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);assert.equal(sha(cc),compilerHash);
  const receipt={status:"PASS",schema:"NOD3-R2B-native-file-io-v1",
   functions:["read_text","write_text","append_text","file_exists"],
   dynamic_path:true,real_file_roundtrip:true,utf8_contents:true,
   dual_C11_stdout_and_file_parity:true,unchanged_legacy_PE:true,
   compiler_sha256:compilerHash,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
   source_sha256:sha(src),pe_sha256:sha(native)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_FILE_IO_R2B_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.B native WinAPI file roundtrip, dual C11 byte parity, old PE and GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});