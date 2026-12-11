"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe"),src=path.join(root,"examples","general_ir","ir76_args_unwind.n3");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=16000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:800000});
test("R3D IR76 args parser unwind metadata and seven Windows CLI runtime parity cases",()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3d_args_parity");
 fs.mkdirSync(work,{recursive:true});
 try{
  const stable=path.join(work,"stable.exe"),combined=path.join(work,"combined.exe");
  for(const [mode,out]of [["--ir43-native-tagged",stable],["--ir76-native-aslr-unwind",combined]]){
   const r=run(cc,[mode,src,out],work);
   assert.equal(r.status,0,"compiler "+mode+" "+r.stdout+"\n"+r.stderr);
  }
  const cases=[[],["plain"],["a b","c"],['a"b',"back\\slash"],["","x",""],
    ["\\\\server\\share","C:\\path\\",'quoted "test"'],["one","two\tthree",'a\\"b',"trailing\\",""]];
  for(const [i,args]of cases.entries()){
   const a=run(stable,args,work),b=run(combined,args,work);
   assert.equal(a.status,args.length,"old args/"+i+" "+a.stdout+"\n"+a.stderr);
   assert.equal(b.status,a.status,"IR76 args/"+i+" "+b.stdout+"\n"+b.stderr);
   assert.equal(b.stdout.replace(/\r\n/g,"\n"),a.stdout.replace(/\r\n/g,"\n"));
  }
  const b=fs.readFileSync(combined),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,sec=op+b.readUInt16LE(coff+16),pdataRva=b.readUInt32LE(op+112+3*8);
  assert.equal(b.readUInt16LE(coff+2),5);
  const sh=Array.from({length:5},(_,i)=>{const at=sec+i*40;return {name:b.toString("ascii",at,at+8).replace(/\0.*$/,""),rva:b.readUInt32LE(at+12),raw:b.readUInt32LE(at+20)};});
  assert.deepEqual(sh.map(s=>s.name),[".text",".data",".reloc",".pdata",".xdata"]);
  assert.equal(pdataRva,sh[3].rva);
  assert.equal(b.readUInt32LE(op+116+3*8),24,"main + args parser expected");
  const pdataOffset=sh[3].raw;
  const second=sh[3].raw+12;
  const begin=b.readUInt32LE(second),end=b.readUInt32LE(second+4),ud=b.readUInt32LE(second+8);
  assert.ok(begin<end&&ud>=sh[4].rva);
  const dataOffset=sh[4].raw+(ud-sh[4].rva);
  assert.deepEqual([...b.subarray(dataOffset,dataOffset+12)],[1,10,4,0,10,0x74,2,0,5,0x34,1,0]);
  const parser=b.subarray(sh[0].raw+(begin-sh[0].rva),sh[0].raw+(begin-sh[0].rva)+10);
  assert.deepEqual([...parser],[0x48,0x89,0x5c,0x24,8,0x48,0x89,0x7c,0x24,16]);
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR76_ARGS_PARITY_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3D-args-Windows-parity-v1",
   cases:cases.length,IR76_uses_five_PE_sections:true,
   args_helper_has_pdata_record:true,
   args_uses_two_UWOP_SAVE_NONVOL_home_slots:true,
   real_RtlVirtualUnwind_not_yet_tested:true,
   frozen_gp36_sha256:frozen.gp,frozen_zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR76 args 7/7 Windows CLI cases; N69 same bytes, .pdata + 2 SAVE_NONVOL unwind instructions");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:200});}
});