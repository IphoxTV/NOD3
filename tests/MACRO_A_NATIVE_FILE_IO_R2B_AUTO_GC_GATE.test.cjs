"use strict";
/* R2.B integrated: recursive WinAPI I/O, str/UTF8 roots across IR59
 * automatic GC under 88k allocations; reduced parity vs both C11 backends.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_file_io_auto_gc_roots.n3");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,timeout=20000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
const finalText="win:1.4142135623731|ok";
const golden=finalText+"\ntrue\n22\ntrue\n";
test("R2.B WinAPI I/O across 24 recursive frames and IR59 88k allocations",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b_io_gc");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc);
  const orig=path.join(dir,"auto.exe"),old=path.join(dir,"old.exe");
  for(const [mode,exe]of [["--ir59-native-auto-gc",orig],["--ir43-native-tagged",old]]){
   r=run(cc,[mode,src,exe],dir);
   assert.equal(r.status,0,mode+" compiler "+r.stderr);
  }
  const runCase=(exe,label,expectExit,expected,workdir)=>{
   fs.mkdirSync(workdir,{recursive:true});
   const rr=run(exe,[],workdir,19000);
   assert.equal(rr.status,expectExit,label+" runtime "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
   if(expected!==null){
    assert.equal(norm(rr.stdout),expected,label+" output");
    assert.equal(fs.readFileSync(path.join(workdir,"auto_file.txt"),"utf8"),finalText,label+" file bytes");
   }
  };
  runCase(orig,"auto-heavy",0,golden,path.join(dir,"auto_heavy"));
  runCase(old,"old-heavy",2,null,path.join(dir,"old_heavy"));
  const reduced=path.join(dir,"reduced.n3");
  fs.writeFileSync(reduced,fs.readFileSync(src,"utf8")
    .replace("88000","12000").replace("3000000","30000000"));
  for(const [mode,stem]of [["--ir59-native-auto-gc","new_small"],["--ir43-native-tagged","old_small"]]){
   const exe=path.join(dir,stem+".exe");
   r=run(cc,[mode,reduced,exe],dir);
   assert.equal(r.status,0,stem+" compile "+r.stderr);
   runCase(exe,stem,0,golden,path.join(dir,stem+"_wd"));
  }
  for(const [mode,stem]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
   r=run(cc,[mode,reduced,c],dir);
   assert.equal(r.status,0,stem+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,22000);
   assert.equal(r.status,0,stem+" C11 build "+r.stdout+"\n"+r.stderr);
   runCase(exe,stem,0,golden,path.join(dir,stem+"_wd"));
  }
  assert.equal(sha(cc),compilerHash);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B-native-file-io-auto-gc-v1",
   recursion_depth:24,allocations:88000,native_auto_exit:0,native_old_exit:2,
   reduced_dual_C11_stdout_and_file_parity:true,source_sha256:sha(src),
   compiler_sha256:compilerHash,gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_FILE_IO_R2B_AUTO_GC_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.B WinAPI native files across 24 frames, 88k GC, reduced dual General parity");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});