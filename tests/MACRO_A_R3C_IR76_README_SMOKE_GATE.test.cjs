"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:12000,maxBuffer:500000});
test("R3C README CLI example actually builds and executes as five-section combined PE64",()=>{
 const original=path.join(root,"examples","general_ir","ir75_recursive_unwind.n3");
 const frozen={compiler:sha(cc),source:sha(original),gp36:sha(gp),zip:sha(zip)};
 const work=path.join(build,"macro_a_r3c_ir76_readme_smoke");fs.mkdirSync(work,{recursive:true});
 try{
  const out=path.join(work,"recursive_unwind.exe");
  let r=run(cc,["--ir76-native-aslr-unwind",original,out],work);
  assert.equal(r.status,0,"README IR76 CLI failed "+r.stdout+"\n"+r.stderr);
  const b=fs.readFileSync(out),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,sh=op+b.readUInt16LE(coff+16);
  assert.equal(b.readUInt16LE(coff+2),5);
  const names=Array.from({length:5},(_,i)=>b.toString("ascii",sh+40*i,sh+40*i+8).replace(/\0.*$/,""));
  assert.deepEqual(names,[".text",".data",".reloc",".pdata",".xdata"]);
  assert.ok((b.readUInt16LE(op+70)&0x160)===0x160);
  assert.equal(b.readUInt32LE(op+116+3*8),4*12,"four runtime function unwind records");
  r=run(out,[],work);
  assert.equal(r.status,64,"README IR76 executable gave incorrect result "+r.stdout+"\n"+r.stderr);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),"N3TIR75\n");
  assert.equal(sha(cc),frozen.compiler);assert.equal(sha(original),frozen.source);
  assert.equal(sha(gp),frozen.gp36);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3C_IR76_README_SMOKE_GATE.json"),JSON.stringify({
   status:"PASS",schema:"NOD3-R3C-IR76-README-demo-v1",five_sections:names,
   compile_exit:0,actual_runtime_exit:64,stdout:"N3TIR75\n",
   compiler_sha256:frozen.compiler,source_sha256:frozen.source,
   gp36_sha256:frozen.gp36,zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR76 README sample compiled to five-section PE64, Windows exit 64 and output N3TIR75");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:140});}
});