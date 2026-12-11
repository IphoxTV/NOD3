"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const source=path.join(root,"examples","general_ir","native_auto_gc_string_roots.n3");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=19000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const norm=x=>x.replace(/\r\n/g,"\n");
const golden="xyzabc\nyzab\ntrue\ntrue\nxYzAbC\ntrue\n";
test("R2.A strings with IR59 auto-GC: 88k temporary lists and persistent string roots",()=>{
 const baseline={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2a_string_roots");fs.mkdirSync(dir,{recursive:true});
 try{
  const auto=path.join(dir,"auto.exe"),manual=path.join(dir,"manual.exe");
  let r=run(cc,["--ir59-native-auto-gc",source,auto],dir);
  assert.equal(r.status,0,"auto compile "+r.stderr);
  r=run(auto,[],dir);
  assert.equal(r.status,0,"auto runtime "+r.stderr+" "+r.signal);
  assert.equal(norm(r.stdout),golden);
  r=run(cc,["--ir43-native-tagged",source,manual],dir);
  assert.equal(r.status,0,"manual compile "+r.stderr);
  r=run(manual,[],dir);
  assert.equal(r.status,2,"explicit-only GC unexpectedly survived 88k lists");
  const small=path.join(dir,"reduced.n3");
  fs.writeFileSync(small,fs.readFileSync(source,"utf8")
    .replace("88000","12000").replace("3000000","30000000"));
  for(const [mode,name] of [["--ir43-native-tagged","old.exe"],["--ir59-native-auto-gc","new.exe"]]){
   const dest=path.join(dir,name);
   r=run(cc,[mode,small,dest],dir);
   assert.equal(r.status,0,mode+" smaller compile "+r.stderr);
   r=run(dest,[],dir);
   assert.equal(r.status,0,mode+" smaller run "+r.stderr);
   assert.equal(norm(r.stdout),golden);
  }
  assert.equal(sha(cc),baseline.cc);
  assert.equal(sha(gp),baseline.gp);
  assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS",schema:"NOD3-R2A-strings-with-auto-gc-v1",
   allocations:88000,auto_exit:0,manual_exit:2,
   retained_strings_after_gc:true,reduced_case_parity:true,
   source_sha256:sha(source),compiler_sha256:baseline.cc,
   gp36_sha256:baseline.gp,gp36_zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_STRINGS_R2A_AUTO_GC_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2.A strings rooted across IR59 88k auto-GC allocations, GP36 unchanged");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});