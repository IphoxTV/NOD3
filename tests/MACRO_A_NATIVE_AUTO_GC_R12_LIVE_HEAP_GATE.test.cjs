"use strict";
/* R1.2 retained-segment stress, not a near-64MiB qualification. */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const src=path.join(root,"examples","general_ir","native_auto_gc_live_heap.n3");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=19000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const golden="25\n49999\n49999\ntrue\n49999\n49999\ntrue\n";
test("R1.2 retained segment chains survive auto-GC over 1.25m live list elements",()=>{
 const dir=path.join(build,"macro_a_r12_live_heap");fs.mkdirSync(dir,{recursive:true});
 const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
 const baseline={gp:sha(gp),zip:sha(zip),compiler:sha(compiler)};
 try{
  const pe=path.join(dir,"auto.exe");
  let r=run(compiler,["--ir59-native-auto-gc",src,pe],dir);
  assert.equal(r.status,0,"compile "+r.stderr);
  r=run(pe,[],dir,19000);
  assert.equal(r.status,0,"auto runtime "+r.stderr+" "+r.signal);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),golden);
  const old=path.join(dir,"manual.exe");
  r=run(compiler,["--ir43-native-tagged",src,old],dir);
  assert.equal(r.status,0,"manual compile "+r.stderr);
  const oldResult=run(old,[],dir,19000);
  assert.ok(oldResult.status===0||oldResult.status===2,"unexpected old status");
  if(oldResult.status===0)assert.equal(oldResult.stdout.replace(/\r\n/g,"\n"),golden);
  assert.equal(sha(gp),baseline.gp);
  assert.equal(sha(zip),baseline.zip);
  assert.equal(sha(compiler),baseline.compiler);
  const receipt={status:"PASS",schema:"N3TIR59-R12-retained-segments-v1",
   retained_ranges:25,elements_each:50000,dead_lists:12000,
   manual_exit:oldResult.status,auto_exit:0,
   near_budget_qualification:false,
   source_sha256:sha(src),compiler_sha256:baseline.compiler,
   gp36_sha256:baseline.gp,zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_AUTO_GC_R12_LIVE_HEAP_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R1.2 retained segment chains 25*50k values, 12k dead lists; manual exit="+oldResult.status);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});