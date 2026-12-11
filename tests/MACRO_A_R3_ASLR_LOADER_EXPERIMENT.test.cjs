"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=12000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
const align=(x,a)=>Math.ceil(x/a)*a;
function patchReloc(input,output){
 const src=fs.readFileSync(input),pe=src.readUInt32LE(0x3c),coff=pe+4,opt=coff+20,secs=opt+src.readUInt16LE(coff+16);
 assert.equal(src.readUInt16LE(coff+2),2,"expected two section NOD3 layout");
 assert.equal(src.readUInt16LE(opt),0x20b);
 assert.equal(secs+3*40,512,"third section header must fit SizeOfHeaders");
 const data=secs+40,raw=src.readUInt32LE(data+16),dataRVA=src.readUInt32LE(data+12);
 const dataSize=src.readUInt32LE(data+8),dataOffset=src.readUInt32LE(data+20);
 assert.equal(dataOffset+raw,src.length,"no overlay");
 const rva=align(dataRVA+Math.max(dataSize,raw),4096);
 const out=Buffer.alloc(src.length+512);src.copy(out,0);
 out.writeUInt16LE(3,coff+2);
 out.writeUInt16LE(out.readUInt16LE(opt+70)|0x60,opt+70);/* DYNAMIC_BASE + HIGH_ENTROPY_VA */
 out.writeUInt32LE(align(rva+12,4096),opt+56);
 out.writeUInt32LE(rva,opt+112+5*8);
 out.writeUInt32LE(12,opt+112+5*8+4);
 const sec=secs+80;
 out.write(".reloc",sec,"ascii");
 out.writeUInt32LE(12,sec+8);out.writeUInt32LE(rva,sec+12);
 out.writeUInt32LE(512,sec+16);out.writeUInt32LE(src.length,sec+20);
 out.writeUInt32LE(0x42000040,sec+36);/* initialized/read/discardable */
 // All generated address operands are RIP-relative or numeric immediates.
 // A valid single relocation block with two ABSOLUTE padding entries:
 // no absolute VA fixups are needed for this sample's code.
 out.writeUInt32LE(0x1000,src.length);
 out.writeUInt32LE(12,src.length+4);
 out.writeUInt16LE(0,src.length+8);out.writeUInt16LE(0,src.length+10);
 fs.writeFileSync(output,out);
 return {bytes:out.length,reloc_rva:rva,reloc_size:12,
  dllflags:out.readUInt16LE(opt+70),imagebase:"0x"+out.readBigUInt64LE(opt+24).toString(16)};
}
const getBase=pid=>{
 const ps='(Get-Process -Id '+pid+' -ErrorAction Stop).MainModule.BaseAddress.ToInt64()';
 const r=run("powershell.exe",["-NoProfile","-NonInteractive","-Command",ps],root,8000);
 assert.equal(r.status,0,"base query failed "+r.stdout+"\n"+r.stderr);
 const value=r.stdout.trim().match(/-?\d+/);
 assert.ok(value,"no process base "+r.stdout);
 return BigInt(value[0]);
};
async function launch(exe,cwd){
 const proc=cp.spawn(exe,[],{cwd,windowsHide:true,stdio:["pipe","pipe","pipe"]});
 let out="",err="";
 proc.stdout.on("data",b=>{out+=b.toString()});
 proc.stderr.on("data",b=>{err+=b.toString()});
 const finished=new Promise((resolve,reject)=>{
  proc.once("error",reject);
  proc.once("close",(status,signal)=>resolve({status,signal,stdout:out,stderr:err}));
 });
 try{
  assert.ok(Number.isSafeInteger(proc.pid),"no spawned child pid");
  const base=getBase(proc.pid);
  proc.stdin.end();
  const result=await Promise.race([finished,
   new Promise((_,reject)=>setTimeout(()=>reject(Error("ASLR sample did not exit")),8500))]);
  return {base:"0x"+base.toString(16),status:result.status,
   stdout:result.stdout.replace(/\r\n/g,"\n"),stderr:result.stderr};
 }finally{try{proc.stdin.end();proc.kill()}catch{}await Promise.race([finished.catch(()=>{}),new Promise(resolve=>setTimeout(resolve,500))]);}
}
test("R3 isolated patched PE reloc section: real Windows loader base randomized without altering compiler",async()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3_aslr_loader_probe");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const graphSource=path.join(root,"examples","general","graphs","parabola.n3");
  const graphDir=path.join(dir,"graphs");fs.mkdirSync(graphDir,{recursive:true});
  fs.copyFileSync(graphSource,path.join(graphDir,"parabola.n3"));
  const source=path.join(dir,"main.n3"),plain=path.join(dir,"plain.exe"),candidate=path.join(dir,"aslr_candidate.exe");
  fs.writeFileSync(source,'graph "graphs/parabola.n3" as physics;\nfn main()->int { let unused: str = read_stdin(); let m: map = physics_seek(0); print("aslr", m["y"],len(unused)); return 0; }\n');
  let r=run(cc,["--ir43-native-tagged",source,plain],dir);assert.equal(r.status,0,"native build "+r.stdout+"\n"+r.stderr);
  const patch=patchReloc(plain,candidate),cwd=path.join(dir,"runtime");fs.mkdirSync(cwd,{recursive:true});
  const baseline=await launch(plain,cwd);
  assert.equal(baseline.status,0,"plain runtime "+JSON.stringify(baseline));
  const actual=await launch(candidate,cwd);
  assert.equal(actual.status,0,"patched runtime "+JSON.stringify(actual));
  assert.equal(actual.stdout,baseline.stdout,"rebase changed program output");
  assert.equal(actual.stdout,"aslr 25 0\n","graph mode output unexpectedly changed");
  const randomized=BigInt(actual.base)!==BigInt(patch.imagebase);
  assert.ok(randomized,"DYNAMIC_BASE patch did not result in observed rebase");
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3_ASLR_LOADER_EXPERIMENT.json"),JSON.stringify({
   status:"EXPERIMENT_PASS",schema:"NOD3-R3-isolated-reloc-loader-v1",
   compiler_unchanged:true,reloc_block_only_absolute_padding:true,
   original:baseline,patched:actual,patch,actual_rebase_observed:randomized,
   graph_seek_output_equal:true,not_default_aslr:true,unwind_still_missing:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[R3] isolated ASLR PE loaded at "+actual.base+" vs preferred "+patch.imagebase+
    ", original at "+baseline.base+", graph result preserved. NO production promotion.");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:140});}
});