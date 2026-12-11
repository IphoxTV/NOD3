"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe"),source=path.join(root,"examples","general_ir","native_try_read_memory_budget.n3");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=30000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("N3TIR65 near-64MiB read failure yields memory_budget map without exit or corruption",()=>{
 const baseline={cc:sha(compiler),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b2_budget");fs.mkdirSync(dir,{recursive:true});
 try{
  const exe=path.join(dir,"budget.exe"),wd=path.join(dir,"work");fs.mkdirSync(wd,{recursive:true});
  fs.writeFileSync(path.join(wd,"budget.txt"),Buffer.alloc(32768,0x5a));
  let r=run(compiler,["--ir43-native-tagged",source,exe],dir);
  assert.equal(r.status,0,"compiler "+r.stdout+"\n"+r.stderr);
  r=run(exe,[],wd,27000);
  assert.equal(r.status,0,"memory budget expected result not process crash "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),"false\nmemory_budget\ntrue\ntrue\n");
  assert.equal(fs.statSync(path.join(wd,"budget.txt")).size,32768);
  assert.equal(sha(compiler),baseline.cc);assert.equal(sha(gp),baseline.gp);assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B2-try-read-memory-budget-v1",
    live_accounting_near_cap:true,memory_budget_map:true,no_exit:true,
    file_unchanged:true,source_sha256:sha(source),compiler_sha256:baseline.cc,
    gp36_sha256:baseline.gp,zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_TRY_FILE_R2B2_BUDGET_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR65 near-64MiB heap fails as memory_budget map, process continues, input file untouched");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});