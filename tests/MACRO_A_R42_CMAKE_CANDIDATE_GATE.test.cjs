"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),unified=path.join(root,"build_general","unified"),
 cc=path.join(root,"build_general","r42_cmake_build","Release","nod3c_unified_r42.exe"),
 gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 gpzip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R4.2 candidate compiler from CURRENT sources: Unicode rejection, IR43 parity, IR76 runtime",()=>{
 assert.ok(fs.existsSync(cc),"CMake source-current Release output is missing");
 const b={gp:sha(gp),zip:sha(gpzip),candidate:sha(cc)},work=path.join(unified,"macro_a_r42_candidate_smoke");
 fs.mkdirSync(work,{recursive:true});
 try{
  let r=run(cc,["--version"],work);
  assert.equal(r.status,0);assert.match(r.stdout,/1\.0 HOLD/);
  const source=path.join(work,"unicode.n3"),exe=path.join(work,"unicode.exe"),cwd=path.join(work,"wd");
  fs.mkdirSync(cwd,{recursive:true});
  fs.writeFileSync(path.join(cwd,"café.txt"),"KEEP_ORIGINAL","utf8");
  fs.writeFileSync(source,'fn main()->int { let a:map=try_write_text("café.txt","BAD"); print(a["ok"]); print(a["error"]); print(file_exists("café.txt")); return 0; }\n');
  r=run(cc,["--ir79-native-auto-gc-aslr-unwind",source,exe],work);
  assert.equal(r.status,0,"IR79 build "+r.stderr);
  r=run(exe,[],cwd);
  assert.equal(r.status,0);assert.equal(r.stdout.replace(/\r\n/g,"\n"),"false\ninvalid_path\nfalse\n");
  assert.deepEqual(fs.readdirSync(cwd),["café.txt"]);
  assert.equal(fs.readFileSync(path.join(cwd,"café.txt"),"utf8"),"KEEP_ORIGINAL");
  const integrated=path.join(work,"integrated.exe"),legacy=path.join(root,"examples","general_ir","native_tagged_integrated.n3");
  r=run(cc,["--ir43-native-tagged",legacy,integrated],work);
  assert.equal(r.status,0,"historical compile "+r.stderr);
  assert.equal(sha(integrated),sha(path.join(unified,"nod3_tagged_integrated_demo.exe")),"historical PE changed");
  const srcdir=path.join(work,"bundle");fs.mkdirSync(srcdir,{recursive:true});
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(srcdir,"graphs"),{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general_ir","ir77_all_helpers.n3"),path.join(srcdir,"main.n3"));
  const combined=path.join(work,"combined.exe");
  r=run(cc,["--ir76-native-aslr-unwind",path.join(srcdir,"main.n3"),combined],work);
  assert.equal(r.status,0,"IR76 build "+r.stderr);
  r=run(combined,["one","two words"],work);
  assert.equal(r.status,2);assert.equal(r.stdout.replace(/\r\n/g,"\n"),"0.3\n");
  assert.equal(sha(cc),b.candidate);assert.equal(sha(gp),b.gp);assert.equal(sha(gpzip),b.zip);
  const sources=[
   "src/nod3c_unified_entry.c","src/nod3_typed_ir.c","src/nod3_ir36_c11_emit.h",
   "src/nod3_ir43_tagged_emit.h","src/nod3_ir64_native_file_io.h",
   "src/nod3_ir65_try_file_io.h","src/nod3_ir70_native_lock.h",
   "src/nod3_ir71_native_atomic.h","src/nod3_native_pe64_gp29.c",
   "build_general/r42_cmake_source/CMakeLists.txt"
  ];
  const source_sha256=Object.fromEntries(sources.map(p=>[p,sha(path.join(root,...p.split("/")))]));
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R42-CMake-source-current-candidate-v2",
    unicode_wrong_filename_prevented:true,legacy_ir43_binary_identical:true,ir76_runtime:true,
    compiler_sha256:b.candidate,source_current_candidate_sha256:b.candidate,
    source_sha256,gp36_sha256:b.gp,gp36_zip_sha256:b.zip};
  fs.writeFileSync(path.join(unified,"MACRO_A_R42_CMAKE_CANDIDATE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.2 CANDIDATE] source-current MSVC Release compiler sha256="+b.candidate);
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:6,retryDelay:150});}
});