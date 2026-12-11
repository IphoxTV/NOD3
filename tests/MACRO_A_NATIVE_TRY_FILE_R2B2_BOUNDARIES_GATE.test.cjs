"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,timeout=15000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:800000});
const norm=s=>s.replace(/\r\n/g,"\n");
const prog=s=>"fn main()->int { "+s+" return 0; }\n";
const read=s=>prog('let r:map=try_read_text("'+s+'"); print(r["ok"]); print(r["error"]); print(r["value"]==nil); print("after_failure");');
test("N3TIR65 fallible I/O boundaries: maps, no truncation, no output overwrite",()=>{
 assert.ok(vc);
 const frozen={cc:sha(compiler),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b2_try_boundaries");fs.mkdirSync(dir,{recursive:true});
 try{
  const cases=[
   {name:"missing",source:read("absent.txt"),expected:"false\nnot_found\ntrue\nafter_failure\n"},
   {name:"binary",source:read("binary.txt"),data:Buffer.from([0x41,0,0x42]),file:"binary.txt",expected:"false\nbinary_unsupported\ntrue\nafter_failure\n"},
   {name:"oversize",source:read("size.txt"),data:Buffer.alloc(32769,0x61),file:"size.txt",expected:"false\ntoo_large\ntrue\nafter_failure\n"},
   {name:"empty",source:prog('let r:map=try_read_text("empty.txt"); print(r["ok"]); print(len(r["value"]));print(r["error"]==nil);'),data:Buffer.alloc(0),file:"empty.txt",expected:"true\n0\ntrue\n"},
   {name:"exact",source:prog('let r:map=try_read_text("exact.txt"); print(r["ok"]);print(len(r["value"]));print(r["error"]==nil);'),data:Buffer.alloc(32768,0x62),file:"exact.txt",expected:"true\n32768\ntrue\n"},
   {name:"invalidread",source:read(""),expected:"false\nnot_found\ntrue\nafter_failure\n"},
   {name:"invalidwrite",source:prog('let r:map=try_write_text("","abc");print(r["ok"]);print(r["error"]);print(r["value"]==nil);'),expected:"false\nopen_failed\ntrue\n"},
   {name:"badparent",source:prog('let r:map=try_write_text("missing_parent/a.txt","abc");print(r["ok"]);print(r["error"]);print(r["value"]==nil);print(file_exists("missing_parent/a.txt"));'),expected:"false\nopen_failed\ntrue\nfalse\n"},
   {name:"recover",source:prog('let e:map=try_read_text("absent.txt");let s:map=try_write_text("recovered.txt","ok");let r:map=try_read_text("recovered.txt");print(e["ok"]);print(e["error"]);print(s["ok"]);print(r["value"]);'),expected:"false\nnot_found\ntrue\nok\n",written:"recovered.txt",contents:"ok"}
  ];
  for(const t of cases){
   const src=path.join(dir,t.name+".n3"),exe=path.join(dir,t.name+".exe"),cwd=path.join(dir,t.name+"_wd");
   fs.mkdirSync(cwd,{recursive:true});fs.writeFileSync(src,t.source);
   if(t.data!==undefined)fs.writeFileSync(path.join(cwd,t.file),t.data);
   let r=run(compiler,["--ir43-native-tagged",src,exe],dir);
   assert.equal(r.status,0,t.name+" emit "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],cwd);
   assert.equal(r.status,0,t.name+" process exit "+r.status+" "+r.stdout+"\n"+r.stderr);
   assert.equal(norm(r.stdout),t.expected,t.name+" unexpected map");
   if(t.written)assert.equal(fs.readFileSync(path.join(cwd,t.written),"utf8"),t.contents);
  }
  const bad=path.join(dir,"bad_type.n3"),prior=path.join(dir,"prior.exe");
  fs.writeFileSync(bad,'fn main()->int {print(try_write_text(123,"abc"));return 0;}\n');
  fs.writeFileSync(prior,"KEEP_PRIOR");
  let rr=run(compiler,["--ir43-native-tagged",bad,prior],dir);
  assert.equal(rr.status,2,"mistyped try_write_text accepted");
  assert.equal(fs.readFileSync(prior,"utf8"),"KEEP_PRIOR");
  const binary=path.join(dir,"binary.n3");
  for(const [mode,stem] of [["--general-ir","oracle_ir"],["--general-legacy","oracle_legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe"),bat=path.join(dir,stem+".cmd");
   rr=run(compiler,[mode,binary,c],dir);assert.equal(rr.status,0,stem+" emit "+rr.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   rr=run("cmd.exe",["/d","/c",bat],root,20000);
   assert.equal(rr.status,0,stem+" compile "+rr.stdout+"\n"+rr.stderr);
   rr=run(exe,[],path.join(dir,"binary_wd"));
   assert.equal(rr.status,0,stem+" runtime "+rr.stderr);
   assert.equal(norm(rr.stdout),cases[1].expected,stem+" binary output");
  }
  assert.equal(sha(compiler),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B2-try-file-boundaries-v1",cases:cases.map(c=>c.name),
    expected_failures_return_maps:true,error_does_not_halt:true,read_limit_bytes:32768,
    type_error_preserves_exe:true,binary_dual_C11:true,compiler_sha256:frozen.cc,
    gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_TRY_FILE_R2B2_BOUNDARIES_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR65 nine cases, two C11 oracles, missing/binary/limit/empty/recovery and prior EXE preserved");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});