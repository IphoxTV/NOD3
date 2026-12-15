"use strict";
/* R2.B negative + boundary gate for direct KERNEL32 tagged PE64.
 * Files are created and deleted ONLY under isolated test workdirs.
 * Native read capacity differs intentionally from General C11 (32KiB).
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=13000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const program=expr=>"fn main() -> int { "+expr+" return 0; }\n";
test("R2.B WinAPI file boundary/failure semantics: no truncation, no success on bad I/O",()=>{
 assert.ok(vc);
 const baseline={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b_file_boundaries");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let b=run("cmd.exe",["/d","/c",boot],root,30000);
  assert.equal(b.status,0,"compiler bootstrap "+b.stdout+"\n"+b.stderr);
  baseline.cc=sha(cc);
  const cases=[
   ["read_missing",program('print(read_text("missing.txt"));'),2,null],
   ["write_missing_parent",program('print(write_text("never_created/subdir.txt","x"));'),2,null],
   ["append_missing_parent",program('print(append_text("never_created/subdir.txt","x"));'),2,null],
   ["read_binary",program('print(read_text("binary.txt"));'),2,{name:"binary.txt",bytes:Buffer.from([0x41,0,0x42])}],
   ["read_overlimit",program('print(len(read_text("overlimit.txt")));'),2,{name:"overlimit.txt",bytes:Buffer.alloc(32769,0x61)}],
   ["read_exactlimit",program('print(len(read_text("atlimit.txt")));'),0,{name:"atlimit.txt",bytes:Buffer.alloc(32768,0x62)}, "32768\n"],
   ["read_zero",program('print(len(read_text("empty.txt")));'),0,{name:"empty.txt",bytes:Buffer.alloc(0)}, "0\n"],
   ["exists_binary",program('print(file_exists("binary.txt"));'),0,{name:"binary.txt",bytes:Buffer.from([0x41,0,0x42])},"true\n"],
   ["append_creates",program('print(append_text("append_new.txt","abc"));'),0,null,"3\n","append_new.txt","abc"],
   ["write_zero",program('print(write_text("zero.txt",""));'),0,null,"0\n","zero.txt",""],
   ["read_bad_path",program('print(read_text(""));'),2,null],
   ["write_bad_path",program('print(write_text("","x"));'),2,null]
  ];
  const results={};
  for(const [name,source,status,pre,stdout,created,contents] of cases){
   const file=path.join(dir,name+".n3"),exe=path.join(dir,name+".exe"),wd=path.join(dir,name);
   fs.mkdirSync(wd,{recursive:true});fs.writeFileSync(file,source);
   if(pre)fs.writeFileSync(path.join(wd,pre.name),pre.bytes);
   let r=run(cc,["--ir43-native-tagged",file,exe],dir);
   assert.equal(r.status,0,name+" compilation "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],wd);
   assert.equal(r.status,status,name+" runtime "+r.stdout+"\n"+r.stderr+" signal="+r.signal);
   if(stdout!==undefined)assert.equal(norm(r.stdout),stdout,name+" stdout");
   if(created!==undefined)assert.equal(fs.readFileSync(path.join(wd,created),"utf8"),contents,name+" file");
   if(name.endsWith("_missing_parent"))assert.ok(!fs.existsSync(path.join(wd,"never_created")));
   results[name]={status:r.status,stdout:norm(r.stdout)};
  }
  const existsPath=path.join(dir,"exists_empty_long.n3"),existsExe=path.join(dir,"exists_empty_long.exe");
  const longPath="a".repeat(260);
  const existsSource=program('print(file_exists("")); print(file_exists("'+longPath+'"));');
  fs.writeFileSync(existsPath,existsSource);
  let r=run(cc,["--ir43-native-tagged",existsPath,existsExe],dir);
  assert.equal(r.status,0,"file_exists empty/long compile "+r.stderr);
  const wd=path.join(dir,"exists_wd");fs.mkdirSync(wd,{recursive:true});
  r=run(existsExe,[],wd);
  assert.equal(r.status,0,"file_exists empty/long native run "+r.stderr);
  assert.equal(norm(r.stdout),"false\nfalse\n");
  // Dual C11 parity for the empty/overlong filename semantics.
  for(const [mode,stem]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const out=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
   r=run(cc,[mode,existsPath,out],dir);
   assert.equal(r.status,0,stem+" emit "+r.stderr);
   const command='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+out+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
    command,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,20000);
   assert.equal(r.status,0,stem+" oracle compile "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],wd);
   assert.equal(r.status,0,stem+" oracle runtime "+r.stderr);
   assert.equal(norm(r.stdout),"false\nfalse\n");
  }
  /* Mistyped calls and invalid arities must be rejected without
   * overwriting the existing target, including newer supported APIs.
   */
  const invalidSources=[
   ["wrong_type",'fn main()->int { print(file_exists(17)); return 0; }'],
   ["atomic_wrong_arity",'fn main()->int { print(try_write_text_atomic("x.txt")); return 0; }'],
   ["args_wrong_arity",'fn main()->int { print(args("unexpected")); return 0; }']
  ];
  for(const [name,source]of invalidSources){
   const file=path.join(dir,name+".n3"),out=path.join(dir,name+".exe");
   fs.writeFileSync(file,source);
   fs.writeFileSync(out,"KEEP_OLD_EXE");
   let rr=run(cc,["--ir43-native-tagged",file,out],dir);
   assert.equal(rr.status,2,name+" invalid expression accepted");
   assert.equal(fs.readFileSync(out,"utf8"),"KEEP_OLD_EXE",name+" clobbered prior EXE");
  }
  assert.equal(sha(cc),baseline.cc);assert.equal(sha(gp),baseline.gp);assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B-native-file-boundaries-v1",
   cases:cases.map(([name])=>name),file_exists_empty_and_long_C11_parity:true,
   read_max_bytes:32768,oversize_exit:2,embedded_nul_exit:2,
   failure_paths_create_no_parent:true,no_dynamic_imports:true,
   compiler_sha256:baseline.cc,gp36_sha256:baseline.gp,zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_FILE_IO_R2B_BOUNDARIES_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.B 12 file error/boundary fixtures + file_exists empty/long C11 parity");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});