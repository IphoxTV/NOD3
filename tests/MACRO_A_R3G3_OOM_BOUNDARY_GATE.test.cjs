"use strict";
/* IR79 controlled OOM near 64MiB hard budget.
 * Uses a >64MiB real retained-list workload; must fail with a defined
 * process exit code and without emitting the success marker. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=38000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3.G3 IR79 >64MiB retained heap exits deterministically without success marker",()=>{
 const hashes={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r3g3_oom_boundary");fs.mkdirSync(dir,{recursive:true});
 try{
  const src=path.join(dir,"force_oom.n3"),exe=path.join(dir,"force_oom.exe");
  fs.writeFileSync(src,
    'fn main()->int { print("begin"); let roots:list=list(); var i:int=0;'+
    'while(i<180){ push(roots,range(0,50000)); i=i+1; }'+
    'print("unexpected success"); return 0; }\n');
  const c=run(cc,["--ir79-native-auto-gc-aslr-unwind",src,exe],dir,12000);
  assert.equal(c.status,0,"compile OOM fixture "+c.stdout+" "+c.stderr);
  const before=fs.readdirSync(dir).sort();
  const start=process.hrtime.bigint(),r=run(exe,[],dir,38000),ms=Number((process.hrtime.bigint()-start)/1000000n);
  assert.equal(r.error,undefined,"OOM run timed out or spawn failed "+r.error);
  assert.equal(r.signal,null,"OOM caused process crash "+r.signal);
  assert.equal(r.status,2,"OOM must return bounded failure, not success/crash "+r.status+" "+r.stdout+" "+r.stderr);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),"begin\n","partial result must not report success");
  assert.deepEqual(fs.readdirSync(dir).sort(),before,"OOM unexpectedly modified files");
  assert.equal(sha(cc),hashes.cc);assert.equal(sha(gp),hashes.gp);assert.equal(sha(zip),hashes.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3G3-IR79-64MiB-bounded-OOM-v1",
   target_budget_bytes:67108864,requested_range_count:180,each_range_values:50000,
   process_exit_code:2,success_marker_absent:true,stdout:"begin\n",
   no_new_files_after_failure:true,runtime_ms:ms,
   process_crash_observed:false,allocation_failure_recovery_in_process:false,
   compiler_sha256:hashes.cc,gp36_sha256:hashes.gp,gp36_zip_sha256:hashes.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3G3_OOM_BOUNDARY_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R3.G3] >64MiB retained list budget refused: exit2, no crash, no false success; "+ms+"ms");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});