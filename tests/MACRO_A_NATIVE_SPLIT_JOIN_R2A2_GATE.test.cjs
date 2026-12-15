"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const source=path.join(root,"examples","general_ir","native_split_join_integrated.n3");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=18000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
const expected="4\na|b||\na\nb\n\n\n\nxyz\nXX\n\nSolo\na::b::::\n301\n300\ntrue\n";
test("R2.A2 PE64 split+join: segmented lists, empty fields, two General oracles, errors",()=>{
 assert.ok(vc,"MSVC required");
 const frozen={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a2_split_join");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"bootstrap.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
    'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler bootstrap failed: "+r.stdout+"\n"+r.stderr);
  const baseline=sha(cc);
  const native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",source,native],dir);
  assert.equal(r.status,0,"PE64 compile "+r.stderr);
  r=run(native,[],dir);
  assert.equal(r.status,0,"PE64 runtime "+r.stdout+"\n"+r.stderr+" signal="+r.signal);
  const output=norm(r.stdout);
  assert.equal(output,expected,"PE64 output unexpected");
  for(const [mode,stem] of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,stem+".c"),exe=path.join(dir,stem+".exe");
   r=run(cc,[mode,source,c],dir);
   assert.equal(r.status,0,"C11 emit "+mode+" "+r.stderr);
   const b=path.join(dir,stem+".cmd");
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(b,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",b],root,21000);
   assert.equal(r.status,0,stem+" build "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],dir);
   assert.equal(r.status,0,stem+" runtime "+r.stdout+" "+r.stderr);
   assert.equal(norm(r.stdout),output,"C11 mismatch "+stem);
  }
  for(const [name,program] of [
   ["emptysep",'fn main()->int { print(split("abc","")); return 0; }\n'],
   ["badjoin",'fn main()->int { print(join(list("a",2),".")); return 0; }\n'],
   ["badsep",'fn main()->int { let x:any=2; print(split("abc",x)); return 0; }\n']
  ]){
   const src=path.join(dir,name+".n3"),exe=path.join(dir,name+".exe");
   fs.writeFileSync(src,program);
   r=run(cc,["--ir43-native-tagged",src,exe],dir);
   assert.equal(r.status,0,name+" should compile "+r.stderr);
   r=run(exe,[],dir);
   assert.equal(r.status,2,name+" should exit 2");
  }
  const invalid=path.join(dir,"invalid.n3"),sentinel=path.join(dir,"sentinel.exe");
  fs.writeFileSync(invalid,'fn main()->int { print(join(3,",")); return 0; }\n');
  fs.writeFileSync(sentinel,"DO_NOT_OVERWRITE");
  r=run(cc,["--ir43-native-tagged",invalid,sentinel],dir);
  assert.equal(r.status,2,"static type error accepted");
  assert.equal(fs.readFileSync(sentinel,"utf8"),"DO_NOT_OVERWRITE");
  const integrated=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),integrated],dir);
  assert.equal(r.status,0,"historical compile "+r.stderr);
  assert.equal(sha(integrated),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"old PE mismatch");
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);assert.equal(sha(cc),baseline);
  const receipt={status:"PASS",schema:"NOD3-R2A2-native-split-join-v1",builtins:["split","join"],
    utf8_byte_semantics:true,empty_parts:true,segments_over_128:true,dual_C11:true,
    runtime_negatives:3,compile_negative_target_preserved:true,old_PE_byte_identical:true,
    compiler_sha256:baseline,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
    source_sha256:sha(source),native_exe_sha256:sha(native)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_SPLIT_JOIN_R2A2_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.A2 PE64 split/join, 301 pieces, two C11, negatives, GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});
