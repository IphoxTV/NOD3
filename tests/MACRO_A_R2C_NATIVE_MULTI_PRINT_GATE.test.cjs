"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","native_multi_print_r2c.n3");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(e,args,cwd,t=24000)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR72 native print multi args list/map/record/floats and assert(message) vs 2 C11",()=>{
 assert.ok(vc,"MSVC x64 not found");
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2c_multi_print");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compiler=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native emit "+r.stdout+"\n"+r.stderr);
  const execute=(exe,kind)=>{
   const rr=run(exe,[],dir,17000);
   assert.equal(rr.status,0,kind+" runtime "+rr.stdout+"\n"+rr.stderr+" signal="+rr.signal);
   return norm(rr.stdout);
  };
  const output=execute(native,"native");
  const expected="row 42 true nil <list:3> <map:1> <Agent>\ndecimal 1e-07 -0 end\n\nsingle\n";
  assert.equal(output,expected,"native formatting");
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,22000);
   assert.equal(r.status,0,id+" C11 compile "+r.stdout+"\n"+r.stderr);
   assert.equal(execute(exe,id),output,id+" stdout parity");
  }
  const old=path.join(dir,"historic.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),old],dir);
  assert.equal(r.status,0,"historic emit "+r.stderr);
  assert.equal(sha(old),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"historical PE bytes changed");
  assert.equal(sha(cc),compiler);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2C-multi-print-v1",cases:["seven-value-mixed-print","float-exponent","negative-zero","empty-print","single-print","assert-message-success"],
   native_vs_2_general_C11:true,original_pe_byte_identical:true,
   compiler_sha256:compiler,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_R2C_NATIVE_MULTI_PRINT_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR72 multi-print, list/map/record/exponent, 2 C11, old PE and GP36");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});