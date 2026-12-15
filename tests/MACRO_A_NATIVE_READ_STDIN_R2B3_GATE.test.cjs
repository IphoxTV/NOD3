"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe"),src=path.join(root,"examples","general_ir","native_read_stdin_pipe.n3");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,opts={})=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:opts.timeout||24000,maxBuffer:2000000,input:opts.input});
test("N3TIR67 read_stdin: Win64 pipe exact 1MiB, UTF8, repeated EOF, binary and overflow",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b3_stdin");fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 41",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,{timeout:30000});
  assert.equal(r.status,0,"compiler bootstrap "+r.stdout+"\n"+r.stderr);
  const compilerHash=sha(cc),native=path.join(dir,"native.exe");
  r=run(cc,["--ir43-native-tagged",src,native],dir);assert.equal(r.status,0,"native compile "+r.stdout+"\n"+r.stderr);
  const cases=[
   {name:"empty",input:Buffer.alloc(0),status:0,stdout:"0\nfalse\n0\n"},
   {name:"utf8",input:Buffer.from("abc🙂","utf8"),status:0,stdout:"7\ntrue\n0\n"},
   {name:"exact",input:Buffer.alloc(1048576,0x61),status:0,stdout:"1048576\nfalse\n0\n"},
   {name:"over",input:Buffer.alloc(1048577,0x61),status:2},
   {name:"binary",input:Buffer.from([0x41,0,0x42]),status:2}
  ];
  const evaluate=(exe,name,cases)=>{
   for(const c of cases){
    let rr=run(exe,[],dir,{input:c.input,timeout:20000});
    assert.equal(rr.status,c.status,name+"/"+c.name+" status "+rr.status+" stdout "+rr.stdout+" stderr "+rr.stderr+" signal "+rr.signal);
    if(c.stdout!==undefined)assert.equal(norm(rr.stdout),c.stdout,name+"/"+c.name+" output");
   }
  };
  evaluate(native,"native",cases);
  assert.ok(fs.readFileSync(native).includes(Buffer.from("GetLastError\0","ascii")),"pipe EOF import missing");
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,id+" C11 emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root);
   assert.equal(r.status,0,id+" C11 build "+r.stdout+"\n"+r.stderr);
   evaluate(exe,id,cases);
  }
  const historical=path.join(dir,"historical.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historical],dir);
  assert.equal(r.status,0,"historical compile "+r.stderr);
  assert.equal(sha(historical),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"old PE changed");
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);assert.equal(sha(cc),compilerHash);
  const receipt={status:"PASS",schema:"NOD3-R2B3-native-stdin-v1",
   stdin_limit_bytes:1048576,dual_C11_full_parity:true,reads_to_EOF:true,
   rejects_binary_and_overflow:true,GetLastError_import_conditional:true,
   gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,compiler_sha256:compilerHash,source_sha256:sha(src)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_READ_STDIN_R2B3_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR67 stdin: 1MiB exact, two C11, UTF8, EOF, binary+overflow, GP36/old PE");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});