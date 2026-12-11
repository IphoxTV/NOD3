"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe"),src=path.join(root,"examples","general_ir","native_args_windows.n3");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR69 301 args cross segmented lists, quoted executable path and UTF8 parity",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2b3_args_segments");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const spaced=path.join(dir,"directory with spaces");fs.mkdirSync(spaced,{recursive:true});
  const native=path.join(spaced,"application native.exe");
  let r=run(cc,["--ir43-native-tagged",src,native],dir);
  assert.equal(r.status,0,"native emit "+r.stderr);
  const args=Array.from({length:298},(_,i)=>"item-"+i);
  args.push("a quoted value","café","🙂");
  const get=(exe,kind)=>{
   const rr=run(exe,args,spaced);
   assert.equal(rr.status,0,kind+" failed "+rr.stdout+"\n"+rr.stderr+" signal="+rr.signal);
   return norm(rr.stdout);
  };
  const output=get(native,"native");
  const lines=output.trimEnd().split("\n");
  assert.equal(lines[0],"301");
  assert.equal(lines.length,302);
  for(let i=0;i<298;i++)assert.equal(lines[i+1],"item-"+i);
  assert.equal(lines[299],"a quoted value");
  // Unicode arguments are compared to the C11 oracle; the active Windows
  // ANSI code page may replace characters not representable in argv[].
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const file=path.join(dir,id+".c"),exe=path.join(spaced,id+" oracle.exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,src,file],dir);assert.equal(r.status,0,id+" emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+file+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root);assert.equal(r.status,0,id+" C11 compile "+r.stdout+"\n"+r.stderr);
   assert.equal(get(exe,id),output,"301 args byte parity vs "+id);
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B3-native-args-301-v1",arguments:301,
   multi_segment_list:true,quoted_executable:true,dual_C11_ANSI_parity:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ARGS_R2B3_SEGMENTS_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] 301 command-line args with Unicode/quotes & spaced EXE path, native vs 2 C11");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});