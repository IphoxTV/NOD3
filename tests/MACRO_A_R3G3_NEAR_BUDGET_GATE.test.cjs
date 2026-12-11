"use strict";
/* IR79 near-budget test: actual retained managed objects, not synthetic
 * byte counter arithmetic. Does not promise OOM recovery on arbitrary
 * single-expression allocations. */
const {test}=require("node:test"),assert=require("node:assert/strict"),
 fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=18000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("IR79 retained live-heap near 64MiB budget and manual OOM counterexample",()=>{
 const hash={cc:sha(compiler),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3g3_near_budget");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const original=fs.readFileSync(path.join(root,"examples","general_ir","native_auto_gc_live_heap.n3"),"utf8");
  const changed=original.replace("keep_many(25)","keep_many(145)")
    .replaceAll("roots[24][49999]","roots[144][49999]")
    .replace("memory_used() > 5000000","memory_used() > 45000000");
  assert.notEqual(original,changed);
  const file=path.join(dir,"near_budget.n3");fs.writeFileSync(file,changed);
  const expected="145\n49999\n49999\ntrue\n49999\n49999\ntrue\n";
  const results=[];
  for(const mode of ["--ir59-native-auto-gc","--ir79-native-auto-gc-aslr-unwind"]){
   const dest=path.join(dir,mode.includes("ir79")?"combined.exe":"auto.exe");
   const c=run(compiler,[mode,file,dest],dir);
   assert.equal(c.status,0,"compile "+mode+" "+c.stderr);
   const time=process.hrtime.bigint(),r=run(dest,[],dir,28000);
   const elapsedMs=Number((process.hrtime.bigint()-time)/1000000n);
   assert.equal(r.status,0,mode+" runtime "+r.stdout+" "+r.stderr+" signal "+r.signal);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),expected,mode+" roots/memory");
   results.push({mode,exit:r.status,elapsed_ms:elapsedMs,stdout:r.stdout.replace(/\r\n/g,"\n")});
  }
  assert.equal(sha(compiler),hash.cc);assert.equal(sha(gp),hash.gp);assert.equal(sha(zip),hash.zip);
  const receipt={schema:"NOD3-R3G3-real-retained-near-budget-v1",status:"PASS_RESTRICTED",
   retained_lists:145,elements_each:50000,minimum_charged_bytes:45000000,dead_lists:12000,
   results,root_alias_survived:true,
   exact_near_64MiB_boundary_tested:false,
   hostile_allocation_failure_tested:false,
   compiler_sha256:hash.cc,gp36_sha256:hash.gp,gp36_zip_sha256:hash.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3G3_NEAR_BUDGET_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R3.G3] 145 x 50000 retained list items >45 MB and 12000 dead lists; IR59 and IR79 both retain live roots");
 } finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});