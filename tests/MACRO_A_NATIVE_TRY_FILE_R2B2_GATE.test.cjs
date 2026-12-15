"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_try_file_io_roundtrip.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(e,a,c,t=25000)=>cp.spawnSync(e,a,{cwd:c,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
const golden="false\nnot_found\ntrue\ntrue\n10\ntrue\ntrue\nHello 🙂\ntrue\nfalse\nopen_failed\ntrue\nfalse\n";
test("N3TIR65 native try_read/write: structured maps, side effects, 2 C11 oracles",()=>{
 assert.ok(vc,"MSVC x64 missing");
 const frozen={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b2_try_io");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compiler=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native compile "+r.stdout+"\n"+r.stderr);
  const runCase=(exe,id)=>{
   const workdir=path.join(dir,id);fs.mkdirSync(workdir,{recursive:true});
   const rr=run(exe,[],workdir,18000);
   assert.equal(rr.status,0,id+" runtime "+rr.stdout+"\n"+rr.stderr+" signal="+rr.signal);
   assert.equal(norm(rr.stdout),golden,id+" output");
   assert.equal(fs.readFileSync(path.join(workdir,"status.txt"),"utf8"),"Hello 🙂",id+" file bytes");
   assert.ok(!fs.existsSync(path.join(workdir,"no_parent")),"unexpected parent created");
  };
  runCase(native,"native");
  const pe=fs.readFileSync(native);
  assert.ok(pe.includes(Buffer.from("GetLastError\0","ascii")),"conditional GetLastError import missing");
  for(const [mode,id] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   const command='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",command,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,23000);
   assert.equal(r.status,0,id+" C11 build "+r.stdout+"\n"+r.stderr);
   runCase(exe,id);
  }
  const legacy=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),legacy],dir);
  assert.equal(r.status,0,"historical compile "+r.stderr);
  assert.equal(sha(legacy),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"old PE changed");
  assert.ok(!fs.readFileSync(legacy).includes(Buffer.from("GetLastError\0","ascii")),"try-only import leaked to legacy");
  assert.equal(sha(cc),compiler);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B2-native-try-file-v1",functions:["try_read_text","try_write_text"],
    errors:["not_found","open_failed"],structured_maps:true,dual_C11_file_and_stdout_parity:true,
    conditional_last_error_import:true,legacy_PE_byte_identical:true,
    compiler_sha256:compiler,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
    source_sha256:sha(src),pe_sha256:sha(native)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_TRY_FILE_R2B2_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR65 native try_* structured map, two C11, file bytes, conditional import, GP36 and legacy frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});
