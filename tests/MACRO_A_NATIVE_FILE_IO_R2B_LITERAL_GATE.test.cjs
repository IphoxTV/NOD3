"use strict";
/* R2.B literal statement frontend routing: old GP35 fixed path is frozen;
 * new tagged backend must emit General WinAPI opcodes even for literals.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_file_io_literal_statement.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=19000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
test("R2.B literal-statement I/O: GP35 legacy and native tagged + both C11",()=>{
 assert.ok(vc);
 const baseline={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b_literal_file");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc);
  const execAndCompare=(exe,name)=>{
   const wd=path.join(dir,name);fs.mkdirSync(wd,{recursive:true});
   let rr=run(exe,[],wd,18000);
   assert.equal(rr.status,0,name+" runtime "+rr.stdout+"\n"+rr.stderr+" signal="+rr.signal);
   assert.equal(norm(rr.stdout),"AB\n",name+" stdout");
   assert.equal(fs.readFileSync(path.join(wd,"r2b_literal.txt"),"utf8"),"AB",name+" file");
  };
  for(const [mode,name]of [["--ir35-native","GP35"],["--ir43-native-tagged","tagged"]]){
   const exe=path.join(dir,name+".exe");
   r=run(cc,[mode,src,exe],dir);
   assert.equal(r.status,0,name+" compile "+r.stdout+"\n"+r.stderr);
   execAndCompare(exe,name);
  }
  for(const [mode,name]of [["--general-ir","C11_IR"],["--general-legacy","C11_legacy"]]){
   const c=path.join(dir,name+".c"),exe=path.join(dir,name+".exe");
   r=run(cc,[mode,src,c],dir);
   assert.equal(r.status,0,name+" emit "+r.stderr);
   const batch=path.join(dir,name+".cmd");
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
    cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",batch],root,22000);
   assert.equal(r.status,0,name+" build "+r.stdout+"\n"+r.stderr);
   execAndCompare(exe,name);
  }
  assert.equal(sha(cc),compilerHash);assert.equal(sha(gp),baseline.gp);assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B-literal-statement-legacy-v1",
   legacy_GP35_native:true,native_tagged:true,dual_general_C11:true,
   file_bytes:"AB",stdout:"AB",source_sha256:sha(src),
   compiler_sha256:compilerHash,gp36_sha256:baseline.gp,zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_FILE_IO_R2B_LITERAL_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.B fixed literal statements: GP35, tagged, both C11, file effects match");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});