"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),
 fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const {inspect}=require("./helpers/pe64_validator.cjs");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:12000,maxBuffer:1000000});
test("R3.F PE64 section/RVA/unwind validation rejects malformed images without touching generated output",()=>{
 const hash={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3f_integrity");
 fs.mkdirSync(work,{recursive:true});
 try{
  const src=path.join(work,"source");fs.mkdirSync(src,{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general_ir","ir77_all_helpers.n3"),path.join(src,"main.n3"));
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(src,"graphs"),{recursive:true});
  const cases=[["--ir43-native-tagged","legacy.exe"],["--ir74-native-aslr","aslr.exe"],["--ir76-native-aslr-unwind","unwind.exe"]];
  const good=[];
  for(const [mode,name] of cases){
   const exe=path.join(work,name),r=run(cc,[mode,path.join(src,"main.n3"),exe],work);
   assert.equal(r.status,0,"compile "+mode+" "+r.stdout+" "+r.stderr);
   const data=inspect(exe);
   good.push({mode,name,...data});
   const launched=run(exe,[],work);
   assert.equal(launched.status,0,"load "+name+" "+launched.stderr);
   assert.equal(launched.stdout.replace(/\r\n/g,"\n"),"0.3\n");
  }
  assert.equal(good[0].aslr,false);assert.equal(good[0].frames,0);
  assert.equal(good[1].aslr,true);assert.equal(good[1].frames,0);
  assert.equal(good[2].aslr,true);assert.equal(good[2].frames,24);
  assert.ok(good[2].chained>0,"formatter chained metadata absent");
  assert.equal(good[2].reloc.dir64,0,"current emitter unexpectedly contains DIR64 fixups");
  const baseline=fs.readFileSync(path.join(work,"unwind.exe"));
  const pe=baseline.readUInt32LE(0x3c),op=pe+24,sectionStart=op+baseline.readUInt16LE(pe+4+16);
  const secNo=baseline.readUInt16LE(pe+4+2);
  const sections=Array.from({length:secNo},(_,i)=>{const at=sectionStart+i*40;
   return {name:baseline.toString("ascii",at,at+8).replace(/\0.*$/,""),
    at,offset:baseline.readUInt32LE(at+20),rva:baseline.readUInt32LE(at+12)};});
  const pdata=sections.find(s=>s.name===".pdata"),reloc=sections.find(s=>s.name===".reloc");
  const mutants=[
   ["truncated",b=>b.subarray(0,b.length-1)],
   ["no_nx",b=>(b.writeUInt16LE(b.readUInt16LE(op+70)&~0x100,op+70),b)],
   ["image_size",b=>(b.writeUInt32LE(4096,op+56),b)],
   ["raw_overlap",b=>(b.writeUInt32LE(sections[0].offset,sections[1].at+20),b)],
   ["bad_exception_size",b=>(b.writeUInt32LE(5,op+112+3*8+4),b)],
   ["bad_unwind_rva",b=>(b.writeUInt32LE(1,pdata.offset+8),b)],
   ["overlap_pdata",b=>(b.writeUInt32LE(b.readUInt32LE(pdata.offset),pdata.offset+12),b)],
   ["reloc_unknown_type",b=>(b.writeUInt16LE(0x5000,reloc.offset+8),b)]
  ];
  for(const [name,change] of mutants){
   const b=change(Buffer.from(baseline));
   assert.throws(()=>inspect(b),/PE64 INVALID:/,"mutant "+name+" was accepted");
  }
  assert.equal(sha(cc),hash.cc);assert.equal(sha(gp),hash.gp);assert.equal(sha(zip),hash.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3F-PE64-integrity-v1",
   validProfiles:good.map(({mode,aslr,frames,chained,reloc,sectionNames})=>({mode,aslr,frames,chained,reloc,sectionNames})),
   malformedVariantsRejected:mutants.map(m=>m[0]),corruptionVariants:mutants.length,
   absoluteFixupsQualified:false,Win64AbiAllPathsQualified:false,GCdefaultQualified:false,
   compiler_sha256:hash.cc,gp36_sha256:hash.gp,gp36_zip_sha256:hash.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R3.F] PE64 3 profiles + 8 malformed images fail closed; unwind=24 chained="+good[2].chained+"; no DIR64 claim");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:6,retryDelay:100});}
});