"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","ir76_explicit_gc_unwind.n3"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=17000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3D IR76 GC helper: source-code canonical frame metadata, real GC runtime equals tagged",()=>{
 assert.ok(vc);const frozen={gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3d_gc_runtime");
 fs.mkdirSync(work,{recursive:true});
 try{
  const bat=path.join(work,"boot.cmd");
  fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bat],root,29000);
  assert.equal(r.status,0,"compiler rebuild "+r.stdout+"\n"+r.stderr);
  const current=sha(cc),legacy=path.join(work,"tagged.exe"),native=path.join(work,"unwind.exe");
  for(const [mode,dest]of [["--ir43-native-tagged",legacy],["--ir76-native-aslr-unwind",native]]){
   r=run(cc,[mode,src,dest],work);assert.equal(r.status,0,mode+" build "+r.stdout+"\n"+r.stderr);
   const rr=run(dest,[],work,13000);
   assert.equal(rr.status,0,mode+" runtime "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
   assert.equal(rr.stdout.replace(/\r\n/g,"\n"),"");
  }
  const b=fs.readFileSync(native),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,sh=op+b.readUInt16LE(coff+16);
  assert.equal(b.readUInt16LE(coff+2),5);
  const sections=Array.from({length:5},(_,i)=>{const p=sh+40*i;return {name:b.toString("ascii",p,p+8).replace(/\0.*$/,""),rva:b.readUInt32LE(p+12),off:b.readUInt32LE(p+20),size:b.readUInt32LE(p+8)};});
  assert.deepEqual(sections.map(x=>x.name),[".text",".data",".reloc",".pdata",".xdata"]);
  assert.equal(b.readUInt32LE(op+116+3*8),24,"expected main and GC function");
  const gc=sections[3].off+12,begin=b.readUInt32LE(gc),end=b.readUInt32LE(gc+4),u=b.readUInt32LE(gc+8);
  const codeOff=sections[0].off+begin-sections[0].rva;
  assert.ok(begin<end);
  const prologue=[0x53,0x57,0x56,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x55,0x48,0x89,0xE5];
  assert.deepEqual([...b.subarray(codeOff,codeOff+15)],prologue);
  const xdataOff=sections[4].off+u-sections[4].rva;
  assert.deepEqual([...b.subarray(xdataOff,xdataOff+4)],[1,15,9,5]);
  assert.equal(sections[4].size,44,"20-byte General metadata + 24-byte GC metadata");
  assert.equal(sha(cc),current);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR76_GC_RUNTIME_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3D-IR76-GC-canonical-frame-v1",
   actual_GC_runtime_executed:true,tagged_IR76_runtime_equal:true,
   canonical_GC_RBP_frame:true,gc_unwind_metadata_size:24,
   real_RtlVirtualUnwind_not_yet_executed:true,
   gp36_sha256:frozen.gp,zip_sha256:frozen.zip,compiler_sha256:current
  },null,2)+"\n");
  console.log("[PASS] IR76 explicit GC runtime parity with IR43; canonical 8-save RBP frame, 24-byte UNWIND_INFO");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:200});}
});