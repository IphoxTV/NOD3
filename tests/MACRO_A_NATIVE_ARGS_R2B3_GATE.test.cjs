"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","native_args_windows.n3"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=22000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR69 args native: 7 Windows command lines, quotes and escaping, 2 C11 oracles",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b3_args");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native compile "+r.stdout+"\n"+r.stderr);
  const cases=[
   [],["plain"],["a b","c"],['a"b',"back\\slash"],["","x",""],
   ["\\\\server\\share","C:\\path\\",'quoted "test"'],
   ["one","two\tthree",'a\\"b',"trailing\\",""]
  ];
  const evaluate=(exe,name)=>{
   for(const [i,args] of cases.entries()){
    const rr=run(exe,args,dir,18000);
    assert.equal(rr.status,0,name+"/"+i+" status "+rr.status+" "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
    assert.equal(norm(rr.stdout),[String(args.length),...args].join("\n")+"\n",name+"/"+i+" result");
   }
  };
  evaluate(native,"native");
  const pe=fs.readFileSync(native);
  assert.ok(pe.includes(Buffer.from("GetCommandLineA\0","ascii")),"command line import absent");
  for(const symbol of ["GetEnvironmentVariableA\0","GetLastError\0"])
   assert.ok(!pe.includes(Buffer.from(symbol,"ascii")),"unneeded import present: "+symbol);
  for(const [mode,name]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,name+".c"),exe=path.join(dir,name+".exe"),bat=path.join(dir,name+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,name+" C11 emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root);
   assert.equal(r.status,0,name+" C11 build "+r.stdout+"\n"+r.stderr);
   evaluate(exe,name);
  }
  const historical=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"old PE compile "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"old PE changed");
  assert.equal(sha(cc),compilerHash);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B3-native-args-v1",cases:cases.length,
   MSVC_argv_parity:true,dual_general_C11:true,args_as_GC_managed_list:true,
   conditional_K32_import:true,old_PE_identical:true,
   compiler_sha256:compilerHash,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ARGS_R2B3_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR69 args(): Windows command lines, both C11, KERNEL32 only, old PE and GP36");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});