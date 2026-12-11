"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=18000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("IR75 4-function recursion + native Windows unwind of every function",()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},d=path.join(build,"macro_a_r3b_ir75_multifunction");
 fs.mkdirSync(d,{recursive:true});
 try{
  const boot=path.join(d,"boot.cmd"),probe=path.join(d,"probe.exe");
  const c=path.join(root,"tests","fixtures","ir75_virtual_unwind_probe.c");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,23000);
  assert.equal(r.status,0,"probe build "+r.stdout+"\n"+r.stderr);
  const source=path.join(root,"examples","general_ir","ir75_recursive_unwind.n3"),native=path.join(d,"unwind.exe"),old=path.join(d,"tagged.exe");
  for(const [mode,out]of [["--ir75-native-unwind",native],["--ir43-native-tagged",old]]){
   r=run(cc,[mode,source,out],d);
   assert.equal(r.status,0,mode+" source compile "+r.stdout+"\n"+r.stderr);
  }
  for(const [kind,exe]of [["unwind",native],["tagged",old]]){
   r=run(exe,[],d,16000);
   assert.equal(r.status,64,kind+" recursion result "+r.stdout+"\n"+r.stderr+" signal="+r.signal);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"N3TIR75\n",kind+" stdout");
  }
  const b=fs.readFileSync(native),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20;
  const pdata=b.readUInt32LE(op+112+3*8),pdataSize=b.readUInt32LE(op+116+3*8);
  assert.equal(pdataSize,48,"four RUNTIME_FUNCTION entries expected");
  const sec=op+b.readUInt16LE(coff+16),pdataHeader=sec+80,xdataHeader=sec+120;
  const pdataAt=b.readUInt32LE(pdataHeader+20),xdataAt=b.readUInt32LE(xdataHeader+20);
  const xdataRva=b.readUInt32LE(xdataHeader+12);
  assert.equal(pdata,b.readUInt32LE(pdataHeader+12));
  for(let i=0;i<4;i++){
   const start=b.readUInt32LE(pdataAt+i*12),end=b.readUInt32LE(pdataAt+i*12+4),
     uw=b.readUInt32LE(pdataAt+i*12+8);
   assert.ok(start<end,"empty function "+i);
   if(i)assert.ok(start>=b.readUInt32LE(pdataAt+(i-1)*12+4),"overlapping function intervals");
   assert.equal(uw,xdataRva+20*i);
   assert.equal(b[xdataAt+20*i],1,"UNWIND_INFO version");
   assert.equal(b[xdataAt+20*i+2],8,"unwind slots");
  }
  r=run(probe,[native],d,13000);
  assert.equal(r.status,0,"RtlVirtualUnwind multi-function "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/unwind PASS functions=4/);
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3B_IR75_MULTIFUNCTION_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3B-IR75-multifunction-v1",functions:4,
   recursive_fibonacci:true,custom_call_params:true,runtime_exit:64,
   tagged_and_IR75_stdout_identical:true,
   four_distinct_runtime_function_entries:true,real_RtlVirtualUnwind_all_four:true,
   production_exception_unwind_certified:false,
   gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR75: 4-function recursive executable exit64, each function unwind metadata verified with Windows RtlVirtualUnwind");
 }finally{fs.rmSync(d,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});