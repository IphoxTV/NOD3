"use strict";
/* R1.2 recursion: 24 nested frames preserve live graph/map/string
 * through 88k automatic collections while caller holds a string operand. */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const src=path.join(root,"examples","general_ir","native_auto_gc_recursive_roots.n3");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=20000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
const golden="prealive\ntrue\nalive\ntrue\n";
test("R1.2 recursion: 24-frame roots survive 88k allocations and auto collections",()=>{
 const gpHash=sha(gp),zipHash=sha(zip),compilerHash=sha(compiler);
 const dir=path.join(build,"macro_a_r12_recursive");fs.mkdirSync(dir,{recursive:true});
 try{
  const auto=path.join(dir,"auto.exe"),manual=path.join(dir,"manual.exe");
  let r=run(compiler,["--ir59-native-auto-gc",src,auto],dir);
  assert.equal(r.status,0,"auto compile failed "+r.stderr);
  r=run(auto,[],dir,20000);
  assert.equal(r.status,0,"recursive PE failed "+r.stderr+" "+r.signal);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),golden);
  r=run(compiler,["--ir43-native-tagged",src,manual],dir);
  assert.equal(r.status,0,"manual compile failed "+r.stderr);
  r=run(manual,[],dir,20000);
  assert.equal(r.status,2,"old manual collector must exhaust managed heap");

  const small=path.join(dir,"small.n3");
  fs.writeFileSync(small,fs.readFileSync(src,"utf8")
    .replace("88000","12000").replace("3000000","30000000"));
  let expected="prealive\ntrue\nalive\ntrue\n";
  for(const [mode,name] of [["--ir43-native-tagged","small_old.exe"],["--ir59-native-auto-gc","small_auto.exe"]]){
   const dest=path.join(dir,name);
   r=run(compiler,[mode,small,dest],dir);
   assert.equal(r.status,0,"small "+mode+" compile "+r.stderr);
   r=run(dest,[],dir);
   assert.equal(r.status,0,"small "+mode+" runtime "+r.stderr);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),expected);
  }
  assert.equal(sha(compiler),compilerHash,"compiler changed");
  assert.equal(sha(gp),gpHash,"GP36 changed");
  assert.equal(sha(zip),zipHash,"GP36 zip changed");
  const receipt={status:"PASS",schema:"N3TIR59-R12-recursive-roots-v1",depth:24,allocations:88000,
   auto_gc:true,manual_exhausts:true,small_variant_parity:true,
   source_sha256:sha(src),compiler_sha256:compilerHash,gp36_sha256:gpHash,zip_sha256:zipHash};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_AUTO_GC_R12_RECURSIVE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R1.2 24 recursive frames, 88k allocations, live references, manual OOM, GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});