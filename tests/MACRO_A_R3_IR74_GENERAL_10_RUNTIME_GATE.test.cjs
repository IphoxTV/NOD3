"use strict";
/* N3TIR74: ten ORIGINAL General apps with opt-in ASLR. The original
 * R2.D gate remains authoritative and unmodified. All generated binaries
 * here are tested for a real .reloc section plus dynamic-base flags.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip"),oracleFile=path.join(build,"MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json");
const names=["cli_summary","evaluation_order","graph_bridge","graph_gc_bridge","hybrid_program","log_audit","mod_main","records","recursive_and_collection","text_report"];
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const hashText=s=>crypto.createHash("sha256").update(s.replace(/\r\n/g,"\n")).digest("hex");
const run=(exe,args,cwd,t=15000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:2000000});
function fixture(name,cwd){
 fs.mkdirSync(cwd,{recursive:true});
 if(name==="cli_summary"){fs.writeFileSync(path.join(cwd,"summary.txt"),"alpha\nbeta\n");return ["summary.txt"];}
 if(name==="log_audit"){
  fs.writeFileSync(path.join(cwd,"events.txt"),"INFO ready\nWARN delayed\nERROR fail\n");
  return ["events.txt","audit.txt"];
 }
 if(name==="text_report")fs.writeFileSync(path.join(cwd,"sample.txt"),"RED green red blue red blue");
 return [];
}
function effects(dir){
 return fs.readdirSync(dir).sort().map(name=>{
  const f=path.join(dir,name),stat=fs.statSync(f);
  return {name,bytes:stat.size,sha256:stat.isFile()?sha(f):"NOT_A_FILE"};
 });
}
test("N3TIR74: all ten General applications ASLR-enabled PE64, exit/stdout/file parity vs dual C11",()=>{
 const oracle=JSON.parse(fs.readFileSync(oracleFile,"utf8"));
 assert.equal(oracle.status,"PASS");
 assert.equal(oracle.corpus_examples,10);
 assert.equal(oracle.runtime_parity_all,true);
 assert.equal(oracle.file_side_effect_parity_all,true);
 const baseline={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3_ir74_general_10");
 const orig=path.join(root,"examples","general");
 const files=names.map(name=>({name,sha256:sha(path.join(orig,name+".n3"))}));
 fs.mkdirSync(dir,{recursive:true});
 try{
  const corpus=path.join(dir,"corpus");
  fs.cpSync(orig,corpus,{recursive:true});
  const entries=[];
  for(const name of names){
   const source=path.join(corpus,name+".n3"),exe=path.join(dir,name+".exe"),cwd=path.join(dir,"run_"+name);
   let r=run(cc,["--ir74-native-aslr",source,exe],dir);
   assert.equal(r.status,0,name+" native compilation regressed "+r.stdout+"\n"+r.stderr);
   const argv=fixture(name,cwd);
   const binary=fs.readFileSync(exe),peOff=binary.readUInt32LE(0x3c),coff=peOff+4,op=coff+20;
   assert.equal(binary.readUInt16LE(coff+2),3,name+" requires .reloc section");
   assert.equal(binary.readUInt16LE(op+70)&0x160,0x160,name+" ASLR+NX expected");
   assert.ok(binary.readUInt32LE(op+112+5*8)>0,name+" reloc RVA absent");
   assert.equal(binary.readUInt32LE(op+116+5*8),12,name+" reloc size");
   assert.equal(binary.readUInt32LE(op+112+3*8),0,name+" misleading unwind directory");
   const sec=op+binary.readUInt16LE(coff+16)+2*40;
   assert.equal(binary.toString("ascii",sec,sec+6),".reloc",name+" missing .reloc section name");
   r=run(exe,argv,cwd);
   const ref=oracle.results.find(x=>x.name===name);
   assert.ok(ref&&ref.exit_code===0,"missing C11 oracle "+name);
   const stdoutHash=hashText(r.stdout||"");
   let currentEffects=effects(cwd);
   const exitParity=r.status===0;
   const stdoutParity=stdoutHash===ref.stdout_sha256;
   const fileParity=JSON.stringify(currentEffects)===JSON.stringify(ref.file_effects);
   entries.push({name,exit_code:r.status,signal:r.signal,timed_out:!!r.error,
    stdout_parity:stdoutParity,file_effects_parity:fileParity,
    expected_stdout_sha256:ref.stdout_sha256,observed_stdout_sha256:stdoutHash,
    stdout_snippet:(r.stdout||"").replace(/\r\n/g,"\n").slice(0,800),
    stderr_snippet:(r.stderr||"").slice(0,500),file_effects:currentEffects,
    qualified:exitParity&&stdoutParity&&fileParity});
  }
  assert.deepEqual(names.map(name=>({name,sha256:sha(path.join(orig,name+".n3"))})),files);
  assert.deepEqual([sha(cc),sha(gp),sha(zip)],[baseline.cc,baseline.gp,baseline.zip]);
  const qualified=entries.filter(x=>x.qualified).length;
  const receipt={status:qualified===10?"PASS":"FAIL",schema:"NOD3-R3A-IR74-General-10-runtime-gate-v1",
   source_count:names.length,qualified_native_runtime:qualified,
   reference:"MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json, dual General C11 output and file hashes",
   compiler_sha256:baseline.cc,gp36_sha256:baseline.gp,gp36_zip_sha256:baseline.zip,
   sources:entries};
  fs.writeFileSync(path.join(build,"MACRO_A_R3_IR74_GENERAL_10_RUNTIME_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[R3.A IR74] native runtime "+qualified+"/"+names.length+" compiled corpus apps match historical dual C11");
  for(const x of entries)console.log("["+ (x.qualified?"PARITY":"MISMATCH") +"] "+x.name+
   " exit="+x.exit_code+" stdout="+x.stdout_parity+" files="+x.file_effects_parity+
   (x.qualified?"":" output="+JSON.stringify(x.stdout_snippet)));
  assert.equal(qualified,10,"ASLR-enabled PE64 failed to match dual-C11 corpus");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:120});}
});