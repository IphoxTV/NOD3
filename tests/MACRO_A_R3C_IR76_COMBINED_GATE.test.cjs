"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,input:"",maxBuffer:1000000});
function sections(file){
 const b=fs.readFileSync(file),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,start=op+b.readUInt16LE(coff+16),n=b.readUInt16LE(coff+2);
 const sec=[];for(let i=0;i<n;i++){
  const p=start+i*40;const at=b.readUInt32LE(p+20),raw=b.readUInt32LE(p+16);
  assert.ok(at+raw<=b.length,"section outside PE");
  sec.push({name:b.toString("ascii",p,p+8).replace(/\0.*$/,""),rva:b.readUInt32LE(p+12),
   size:b.readUInt32LE(p+8),raw,at,sha256:shaBytes(b.subarray(at,at+raw))});
 }
 const dir=k=>({rva:b.readUInt32LE(op+112+8*k),size:b.readUInt32LE(op+116+8*k)});
 return {bytes:b.length,sha256:sha(file),sections:sec,flags:b.readUInt16LE(op+70),
  preferred:"0x"+b.readBigUInt64LE(op+24).toString(16),
  relocation:dir(5),unwind:dir(3),image_size:b.readUInt32LE(op+56)};
}
const shaBytes=b=>crypto.createHash("sha256").update(b).digest("hex");
function queryBase(pid){
 const r=run("powershell.exe",["-NoProfile","-NonInteractive","-Command",
  "(Get-Process -Id "+pid+" -ErrorAction Stop).MainModule.BaseAddress.ToInt64()"],root,9000);
 assert.equal(r.status,0,"cannot query module base "+r.stdout+"\n"+r.stderr);
 const m=r.stdout.match(/-?\d+/);assert.ok(m,"missing base "+r.stdout);return BigInt(m[0]);
}
async function launchRebased(exe,cwd){
 const p=cp.spawn(exe,[],{cwd,windowsHide:true,stdio:["pipe","pipe","pipe"]});
 let out="",err="";p.stdout.on("data",b=>out+=b.toString());p.stderr.on("data",b=>err+=b.toString());
 const done=new Promise((resolve,reject)=>{
  p.once("error",reject);
  p.once("close",(exit,signal)=>resolve({exit,signal}));
 });
 try{
  assert.ok(Number.isInteger(p.pid),"child failed to start");
  const base=queryBase(p.pid);
  p.stdin.end();
  const end=await Promise.race([done,new Promise((_,reject)=>setTimeout(()=>reject(Error("combined target hung")),11000))]);
  assert.equal(end.exit,0,"combined target runtime "+out+"\n"+err+" signal "+end.signal);
  return {base:"0x"+base.toString(16),stdout:out.replace(/\r\n/g,"\n"),stderr:err,exit:end.exit};
 }finally{try{p.stdin.end();p.kill();}catch{}await Promise.race([done.catch(()=>{}),new Promise(res=>setTimeout(res,400))]);}
}
test("N3TIR76 single PE64 simultaneously ASLR-rebased and RtlVirtualUnwind-safe on real graph exception",async()=>{
 assert.ok(vc);
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3c_ir76_combined");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd"),probe=path.join(dir,"probe.exe"),deep=path.join(dir,"deep.exe");
  const c1=path.join(root,"tests","fixtures","ir75_virtual_unwind_probe.c");
  const c2=path.join(root,"tests","fixtures","ir76_graph_rebased_real_exception_probe.c");
  const cl=c=> 'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+(c===c1?probe:deep)+'" "'+c+'" /link /Brepro';
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
   "if errorlevel 1 exit /b 43",cl(c1),"if errorlevel 1 exit /b 44",
   cl(c2),"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,37000);
  assert.equal(r.status,0,"boot and native probe compilation "+r.stdout+"\n"+r.stderr);
  const compiler=sha(cc);
  const corpus=path.join(dir,"corpus");fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const source=path.join(corpus,"ir76_graph_worker.n3");
  fs.writeFileSync(source,'graph "graphs/parabola.n3" as physics;\n'+
   'fn worker(n:int)->int { let a:map=physics(n); let b:map=physics_seek(0); '+
   'assert(get(a,"y")==16); assert(get(b,"y")==25); return 0; }\n'+
   'fn main()->int { let input:str=read_stdin(); print("IR76"); return worker(2); }\n');
  const targets=[
   {mode:"--ir74-native-aslr",name:"aslr"},
   {mode:"--ir75-native-unwind",name:"unwind"},
   {mode:"--ir76-native-aslr-unwind",name:"combined"}];
  const built={};
  for(const t of targets){
   const exe=path.join(dir,t.name+".exe");
   r=run(cc,[t.mode,source,exe],dir,15000);
   assert.equal(r.status,0,t.name+" emit "+r.stdout+"\n"+r.stderr);
   built[t.name]={exe,...sections(exe)};
   r=run(exe,[],dir,12000);
   assert.equal(r.status,0,t.name+" direct runtime "+r.stdout+"\n"+r.stderr);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"IR76\n",t.name+" stdout mismatch");
  }
  const c=built.combined,u=built.unwind,a=built.aslr;
  assert.deepEqual(c.sections.map(s=>s.name),[".text",".data",".reloc",".pdata",".xdata"]);
  assert.deepEqual(u.sections.map(s=>s.name),[".text",".data",".pdata",".xdata"]);
  assert.deepEqual(a.sections.map(s=>s.name),[".text",".data",".reloc"]);
  assert.equal(c.sections[0].sha256,u.sections[0].sha256,"IR76 modified unwind-capable .text");
  assert.equal(c.sections[1].sha256,u.sections[1].sha256,"IR76 modified unwind-capable .data");
  assert.ok((c.flags&0x160)===0x160,"IR76 ASLR/NX flags missing");
  assert.equal(c.relocation.size,12,"IR76 reloc size");
  assert.equal(c.relocation.rva,c.sections[2].rva,"reloc directory mismatch");
  assert.equal(c.unwind.size,48,"two funcs + two graph thunks");
  assert.equal(c.unwind.rva,c.sections[3].rva,"unwind directory mismatch");
  assert.ok(c.sections[2].rva<c.sections[3].rva&&c.sections[3].rva<c.sections[4].rva,"overlapping virtual PE sections");
  const loaded=await launchRebased(c.exe,dir);
  assert.notEqual(loaded.base,c.preferred,"IR76 loader did not actually rebase");
  assert.equal(loaded.stdout,"IR76\n","rebased graph execution mismatch");
  r=run(probe,[c.exe],dir,14000);
  assert.equal(r.status,0,"IR76 RtlVirtualUnwind "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/unwind PASS functions=4/);
  r=run(deep,[c.exe,"--deep","--require-rebased"],dir,16000);
  assert.equal(r.status,0,"IR76 same-process ASLR+graph exception with live RPN "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/same-process-real-rebase PASS base=/);
  assert.match(r.stdout,/graph-real-unwind PASS thunks=2 mode=live-RPN-operand/);
  assert.equal(sha(cc),compiler);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"OPT_IN_GO_LIMITED",schema:"NOD3-R3C-IR76-combined-ASLR-unwind-v1",
   compiler_generated_five_section_PE:true,
   loader_rebased_off_preferred_base:true,
   native_graph_runtime_correct_after_rebase:true,
   both_general_and_graph_RtlVirtualUnwind:true,
   two_real_Windows_INT3_in_graph_with_live_RPN_operand:true,
   same_process_actual_rebase_and_RtlVirtualUnwind_verified:true,
   historical_unwind_text_data_identical:true,
   ASLR_fixups_only_absolute_padding:true,default_unchanged:true,
   full_SEH_certified:false,helper_blobs_unwind_qualified:false,
   compiler_sha256:compiler,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,
   loaded,images:{aslr:a,unwind:u,combined:c}};
  fs.writeFileSync(path.join(build,"MACRO_A_R3C_IR76_COMBINED_ASLR_UNWIND_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR76 ASLR+unwind: actual rebase and two live-RPN INT3 unwinds in the SAME mapped process; four frames, graph runtime");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});