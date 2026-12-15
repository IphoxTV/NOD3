"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("R4.2 rebuild unified compiler from checked-in source and preserve GP36 without optional harnesses",()=>{
 assert.ok(vc,"MSVC x64 vcvars64.bat unavailable");
 const prev={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r42_bootstrap");fs.mkdirSync(dir,{recursive:true});
 try{
  const batch=path.join(dir,"rebuild.cmd");fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const r=cp.spawnSync("cmd.exe",["/d","/c",batch],{cwd:root,encoding:"utf8",windowsHide:true,timeout:39500,maxBuffer:1000000});
  assert.equal(r.status,0,"Windows C11 compiler build: "+r.stdout+" "+r.stderr+" signal="+r.signal+" error="+r.error);
  assert.equal(sha(gp),prev.gp);assert.equal(sha(zip),prev.zip);
  const v=cp.spawnSync(cc,["--version"],{cwd:root,encoding:"utf8",windowsHide:true,timeout:5000});
  assert.equal(v.status,0);assert.match(v.stdout,/1\.0 HOLD/);
  const receipt={status:"PASS",schema:"NOD3-R42-source-rebuild-v1",compiler_sha256:sha(cc),
   gp36_sha256:prev.gp,gp36_zip_sha256:prev.zip,version:v.stdout.trim(),source_files_built:2};
  fs.writeFileSync(path.join(build,"MACRO_A_R42_SOURCE_BUILD_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.2] rebuilt unified from local source, compiler SHA="+receipt.compiler_sha256);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:5,retryDelay:150});}
});