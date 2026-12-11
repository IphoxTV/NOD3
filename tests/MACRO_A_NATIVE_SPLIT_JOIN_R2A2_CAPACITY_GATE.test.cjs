"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const okSource=path.join(root,"examples","general_ir","native_split_join_capacity.n3"),
 badSource=path.join(root,"examples","general_ir","native_join_overflow_reject.n3");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
test("R2.A2 PE64 string capacity: exactly 32768 bytes accepted, 65536 rejected",()=>{
 const baseline={compiler:sha(compiler),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a2_capacity");fs.mkdirSync(dir,{recursive:true});
 try{
  for(const [src,stem]of [[okSource,"limit"],[badSource,"overflow"]]){
   const exe=path.join(dir,stem+".exe");
   let r=run(compiler,["--ir43-native-tagged",src,exe],dir);
   assert.equal(r.status,0,stem+" compile "+r.stderr);
   r=run(exe,[],dir,20000);
   if(stem==="limit"){
    assert.equal(r.status,0,"exact limit PE failed "+r.stderr+" signal "+r.signal);
    assert.equal(r.stdout.replace(/\r\n/g,"\n"),"32768\n32769\n32768\n32768\n");
   }else assert.equal(r.status,2,"over-budget join must fail closed");
  }
  assert.equal(sha(compiler),baseline.compiler);
  assert.equal(sha(gp),baseline.gp);
  assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2A2-native-string-capacity-v1",
   max_result_bytes:32768,split_fields:32769,over_limit_bytes:65536,
   overflow_exit_code:2,compiler_sha256:baseline.compiler,
   gp36_sha256:baseline.gp,gp36_zip_sha256:baseline.zip,
   source_ok_sha256:sha(okSource),source_reject_sha256:sha(badSource)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_SPLIT_JOIN_R2A2_CAPACITY_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] split 32769 fields, join exactly 32768 bytes, overflow rejected safely");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});
