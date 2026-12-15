"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const source=path.join(root,"examples","general_ir","ir77_formatter_unwind.n3");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=22000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("IR77 real tagged/IR76 formatter PE runtime with original COFF 19 function table",()=>{
 assert.ok(vc);const frozen={gp:hash(gp),zip:hash(zip)};
 const d=path.join(build,"macro_a_r3d_formatter_unwind");fs.mkdirSync(d,{recursive:true});
 try{
  const bat=path.join(d,"boot.cmd");
  fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bat],root,29000);
  assert.equal(r.status,0,"compiler build "+r.stdout+"\n"+r.stderr);
  const stable=path.join(d,"stable.exe"),out=path.join(d,"ir77.exe");
  for(const [mode,exe]of [["--ir43-native-tagged",stable],["--ir76-native-aslr-unwind",out]]){
   r=run(cc,[mode,source,exe],d);
   assert.equal(r.status,0,mode+" emit "+r.stdout+"\n"+r.stderr);
  }
  const stableRun=run(stable,[],d,15000),actual=run(out,[],d,15000);
  assert.equal(stableRun.status,0,"stable runtime "+stableRun.stdout+"\n"+stableRun.stderr);
  assert.equal(actual.status,stableRun.status,"IR77 runtime "+actual.stdout+"\n"+actual.stderr);
  assert.equal(actual.stdout,stableRun.stdout,"formatter differs in PE runtime");
  const b=fs.readFileSync(out),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,sec=op+b.readUInt16LE(coff+16);
  assert.equal(b.readUInt16LE(coff+2),5);
  assert.equal(b.readUInt32LE(op+116+3*8),12*20,"19 COFF entries plus one General");
  const sh=Array.from({length:5},(_,i)=>{const p=sec+40*i;return {name:b.toString("ascii",p,p+8).replace(/\0.*$/,""),rva:b.readUInt32LE(p+12),raw:b.readUInt32LE(p+20),len:b.readUInt32LE(p+8)};});
  assert.deepEqual(sh.map(s=>s.name),[".text",".data",".reloc",".pdata",".xdata"]);
  assert.equal(sh[4].len,20+344);
  const frames=[];
  for(let i=0;i<20;i++){const p=sh[3].raw+12*i,begin=b.readUInt32LE(p),end=b.readUInt32LE(p+4),u=b.readUInt32LE(p+8);
   assert.ok(begin<end,"empty function "+i);
   assert.ok(i===0||frames.at(-1).end<=begin,"out-of-order or overlap "+i);
   assert.ok(u>=sh[4].rva&&u<sh[4].rva+sh[4].len);
   frames.push({begin,end,unwind:u});
  }
  assert.equal(hash(gp),frozen.gp);assert.equal(hash(zip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3D-IR77-formatter-unwind-integration-v1",
   MSVC_COFL_unwind_entries:19,general_functions:1,
   emitted_sorted_pdata:true,full_original_formatter_xdata:true,
   PE_runtime_equal_to_IR43:true,output:actual.stdout,
   Windows_RtlVirtualUnwind_not_yet_tested:true,
   compiler_sha256:hash(cc),gp36_sha256:frozen.gp,zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR77_FORMATTER_SMOKE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] IR77 original MSVC formatter unwind metadata 19+1 PE entries, correct runtime, identical IR43 output");
 }finally{fs.rmSync(d,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});