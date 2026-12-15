"use strict";
/* R2.A3 exact General str() -> standalone native PE64.
 * Compares 22 representations with two independent C11 oracles.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const source=path.join(root,"examples","general_ir","native_str_exact15_integrated.n3");
const vc=[path.join(process.env.ProgramFiles||"", "Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=25000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
test("R2.A3 native str() exact15: PE64, dual C11, all value types, error preservation",()=>{
 assert.ok(vc,"MSVC required for compiler/oracles");
 const frozen={gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a3_native_str");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const baseline=sha(cc);
  const pe=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",source,pe],dir);
  assert.equal(r.status,0,"native str compile "+r.stdout+"\n"+r.stderr);
  r=run(pe,[],dir,22000);
  assert.equal(r.status,0,"native str runtime "+r.stdout+"\n"+r.stderr+" signal="+r.signal);
  const output=norm(r.stdout);
  assert.equal(output.split("\n").length-1,22,"native str output lines changed");
  assert.match(output,/^0\n-0\n0\.1\n/);
  assert.match(output,/\ntrue\nfalse\nnil\n<list>\n<map>\n<Label>\nHello\n/);
  const cfiles=[path.join(dir,"ir.c"),path.join(dir,"legacy.c")];
  const exes=[path.join(dir,"ir.exe"),path.join(dir,"legacy.exe")];
  for(const [mode,target] of [["--general-ir",cfiles[0]],["--general-legacy",cfiles[1]]]){
   r=run(cc,[mode,source,target],dir);
   assert.equal(r.status,0,"C11 emission "+mode+" "+r.stderr);
  }
  const command=(c,e)=>'cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+e+'" "'+c+'" /link /Brepro';
  const cb=path.join(dir,"oracles.cmd");
  fs.writeFileSync(cb,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   command(cfiles[0],exes[0]),"if errorlevel 1 exit /b 43",
   command(cfiles[1],exes[1]),"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",cb],root,29000);
  assert.equal(r.status,0,"dual C11 build "+r.stdout+"\n"+r.stderr);
  for(const exe of exes){
   r=run(exe,[],dir);
   assert.equal(r.status,0,"C11 runtime "+r.stderr);
   assert.equal(norm(r.stdout),output,"native/C11 str mismatch "+exe);
  }
  const invalid=path.join(dir,"wrong_arity.n3"),sentinel=path.join(dir,"existing.exe");
  fs.writeFileSync(invalid,"fn main()->int { print(str()); return 0; }\n");
  fs.writeFileSync(sentinel,"UNCHANGED");
  r=run(cc,["--ir43-native-tagged",invalid,sentinel],dir);
  assert.equal(r.status,2,"invalid str arity accepted");
  assert.equal(fs.readFileSync(sentinel,"utf8"),"UNCHANGED");
  const historical=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"tagged baseline compile "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")));
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);assert.equal(sha(cc),baseline);
  const receipt={status:"PASS",schema:"NOD3-R2A3-native-str-exact15-v1",builtin:"str",
    formats:22,dual_general_c11:true,numeric_formatter:"exact rational decimal %.15g",
    non_numeric_types:["str","bool","nil","list","map","record","any"],
    compilation_negative_preserves_target:true,old_native_PE_identical:true,
    compiler_sha256:baseline,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
    pe_sha256:sha(pe),source_sha256:sha(source),blob_sha256:sha(path.join(root,"src","nod3_ir63_decimal15_blob.h"))};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_STR_R2A3_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.A3 native PE64 str, exact 15 digits, both General C11, GP36 and old tagged frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});
