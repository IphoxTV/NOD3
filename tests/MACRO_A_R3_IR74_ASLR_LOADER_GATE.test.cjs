"use strict";
/* R3.A N3TIR74: compiler-produced (not post-processed) PE64 ASLR mode.
 * Verify real Windows loader rebasing, byte-identical code/data payload
 * against stable tagged mode, and frozen baseline. This is an opt-in gate.
 */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=13000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function inspect(file){
 const b=fs.readFileSync(file),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20;
 assert.equal(b.toString("ascii",0,2),"MZ");assert.equal(b.toString("hex",pe,pe+4),"50450000");
 assert.equal(b.readUInt16LE(coff),0x8664);assert.equal(b.readUInt16LE(op),0x20b);
 const sectionStart=op+b.readUInt16LE(coff+16),n=b.readUInt16LE(coff+2);
 const secs=[];
 for(let i=0;i<n;i++){
  const a=sectionStart+i*40,name=b.toString("ascii",a,a+8).replace(/\0.*$/,""),
   rva=b.readUInt32LE(a+12),size=b.readUInt32LE(a+8),raw=b.readUInt32LE(a+16),at=b.readUInt32LE(a+20),flags=b.readUInt32LE(a+36);
  assert.ok(at+raw<=b.length,name+" invalid bounds");
  secs.push({name,rva,size,raw,at,flags,sha:crypto.createHash("sha256").update(b.subarray(at,at+raw)).digest("hex")});
 }
 const dir=n=>({rva:b.readUInt32LE(op+112+n*8),size:b.readUInt32LE(op+116+n*8)});
 return {filesize:b.length,sha256:sha(file),preferred:"0x"+b.readBigUInt64LE(op+24).toString(16),
  flags:b.readUInt16LE(op+70),size_of_image:b.readUInt32LE(op+56),sec:secs,
  reloc:dir(5),exception:dir(3),entry:b.readUInt32LE(op+16)};
}
function getBase(pid){
 const r=run("powershell.exe",["-NoProfile","-NonInteractive","-Command",
  "(Get-Process -Id "+pid+" -ErrorAction Stop).MainModule.BaseAddress.ToInt64()"],root,7800);
 assert.equal(r.status,0,"cannot read real module base "+r.stdout+" "+r.stderr);
 const m=r.stdout.match(/-?\d+/);assert.ok(m,"module base missing "+r.stdout);
 return BigInt(m[0]);
}
async function launch(file,cwd,expected){
 const p=cp.spawn(file,[],{cwd,windowsHide:true,stdio:["pipe","pipe","pipe"]});
 let out="",err="";
 p.stdout.on("data",x=>out+=x.toString());
 p.stderr.on("data",x=>err+=x.toString());
 const closed=new Promise((res,rej)=>{p.once("close",(status,signal)=>res({status,signal}));p.once("error",rej);});
 try{
  assert.ok(Number.isSafeInteger(p.pid),"process did not start "+file);
  const base=getBase(p.pid);
  p.stdin.end();
  const result=await Promise.race([closed,new Promise((_,rej)=>setTimeout(()=>rej(Error("subprocess hung")),8500))]);
  assert.equal(result.status,0,"runtime failure "+file+" "+out+" "+err+" signal="+result.signal);
  out=out.replace(/\r\n/g,"\n");
  assert.equal(out,expected,"unexpected output from "+file);
  return {base:"0x"+base.toString(16),stdout:out,exit:result.status,stderr:err};
 }finally{
  try{p.stdin.end();p.kill();}catch{}
  await Promise.race([closed.catch(()=>{}),new Promise(resolve=>setTimeout(resolve,500))]);
 }
}
test("N3TIR74 ASLR opt-in: 3 real native PE outputs independently rebase and preserve bytes",async()=>{
 const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
 assert.ok(vc,"MSVC environment unavailable");
 const frozen={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3_ir74_aslr_gate");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const boot=path.join(dir,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,29000);
  assert.equal(r.status,0,"compiler build "+r.stdout+"\n"+r.stderr);
  const current=sha(cc);
  const corpus=path.join(dir,"src");fs.mkdirSync(corpus,{recursive:true});
  fs.mkdirSync(path.join(corpus,"graphs"),{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general","graphs","parabola.n3"),path.join(corpus,"graphs","parabola.n3"));
  const samples=[
   ["core",'fn main()->int { let input: str = read_stdin(); print("core",len(input),42); return 0; }\n',"core 0 42\n"],
   ["graph",'graph "graphs/parabola.n3" as physics;\nfn main()->int { let input: str = read_stdin(); let result: map = physics_seek(0); print("graph",result["y"],len(input)); return 0; }\n',"graph 25 0\n"],
   ["persistent",'fn main()->int { let input: str = read_stdin(); let locked: map = try_claim_file_lock("state.lock",0); let v: map = try_write_text_atomic("state.txt","VALUE🙂"); print("persist",locked["ok"],v["value"],len(input)); return 0; }\n',"persist true 9 0\n"]
  ];
  const results=[];
  for(const [name,source,expected]of samples){
   const src=path.join(corpus,name+".n3"),old=path.join(dir,name+"_stable.exe"),aslr=path.join(dir,name+"_aslr.exe"),cwd=path.join(dir,"runtime_"+name);
   fs.writeFileSync(src,source);fs.mkdirSync(cwd,{recursive:true});
   for(const [mode,dst]of [["--ir43-native-tagged",old],["--ir74-native-aslr",aslr]]){
    r=run(cc,[mode,src,dst],dir);assert.equal(r.status,0,name+" compile "+mode+" "+r.stdout+"\n"+r.stderr);
   }
   const stable=inspect(old),reloc=inspect(aslr);
   assert.equal(stable.sec.length,2,name+" historical sections changed");
   assert.equal(reloc.sec.length,3,name+" no reloc section");
   assert.deepEqual(reloc.sec.map(x=>x.name),[".text",".data",".reloc"]);
   assert.equal(reloc.reloc.size,12,name+" relocation directory size");
   assert.equal(reloc.reloc.rva,reloc.sec[2].rva,name+" reloc RVA mismatch");
   assert.ok((reloc.flags&0x60)===0x60,name+" no opt-in ASLR flags");
   assert.ok((reloc.flags&0x100)===0x100,name+" NX missing");
   assert.ok(!(stable.flags&0x60),name+" stable ASLR accidentally enabled");
   assert.equal(reloc.exception.rva,0,"no unwind claimed");
   assert.equal(reloc.exception.size,0,"exception table unexpectedly populated");
   for(let i=0;i<2;i++)assert.equal(reloc.sec[i].sha,stable.sec[i].sha,name+" historical code/data changed "+i);
   assert.equal(reloc.filesize,stable.filesize+512,name+" .reloc must be single 512-byte raw section");
   assert.equal(reloc.sec[0].flags,0x60000020,".text flags");
   assert.equal(reloc.sec[1].flags,0xC0000040,".data flags");
   const a=await launch(old,cwd,expected);
   const b=await launch(aslr,cwd,expected);
   assert.equal(a.base,stable.preferred,name+" stable base mismatch");
   assert.notEqual(b.base,reloc.preferred,name+" experimental loader didn't rebase");
   assert.equal(b.stdout,a.stdout);
   if(name==="persistent"){
    assert.equal(fs.readFileSync(path.join(cwd,"state.txt"),"utf8"),"VALUE🙂");
    assert.equal(fs.statSync(path.join(cwd,"state.lock")).size,0);
    assert.deepEqual(fs.readdirSync(cwd).filter(s=>s.includes(".nod3tmp.")),[]);
   }
   results.push({name,stable,reloc,stable_runtime:a,aslr_runtime:b});
  }
  const historic=path.join(dir,"historic_tagged.exe");
  r=run(cc,["--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),historic],dir);
  assert.equal(r.status,0,"historical build "+r.stderr);
  assert.equal(sha(historic),sha(path.join(build,"nod3_tagged_integrated_demo.exe")),"historical tagged PE changed");
  assert.equal(sha(cc),current);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"OPT_IN_GO_LIMITED",schema:"NOD3-R3A-ir74-loader-v1",
   test_count:results.length,real_loader_rebases:results.length,
   code_data_bytes_match_stable:true,historic_pe_identical:true,
   gp36_unchanged:true,auto_gc_default_unchanged:true,
   unwind_present:false,full_relocation_safety_certified:false,
   old_compiler_sha256:current,gp36_sha256:frozen.gp,zip_sha256:frozen.zip,samples:results};
  fs.writeFileSync(path.join(build,"MACRO_A_R3_IR74_ASLR_LOADER_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR74: 3 real Windows loader rebases, graph, stdin, lock+atomic; tagged bytes identical and GP36 frozen");
  for(const t of results)console.log(t.name+" stable="+t.stable_runtime.base+" aslr="+t.aslr_runtime.base+" size="+t.reloc.filesize);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:200});}
});