"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),work=path.join(root,"build_general","unified","macro_a_r43_predecessor_parity");
const old=path.join(root,"build_general","unified","nod3c_unified.exe"),next=path.join(root,"build_general","r42_cmake_build","Release","nod3c_unified_r42.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),gpzip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:12000,maxBuffer:1000000});
test("R4.3 IR80 changes are opt-in; preceding IR43/IR76/IR79 PE outputs byte-identical, GP36 frozen",()=>{
 const oldhash=sha(old),gphash=sha(gp),ziphash=sha(gpzip);
 fs.mkdirSync(work,{recursive:true});
 try{
  const cases=[
   ["ir43","--ir43-native-tagged",path.join(root,"examples","general_ir","native_tagged_integrated.n3"),[]],
   ["ir76","--ir76-native-aslr-unwind",path.join(root,"examples","general_ir","ir77_all_helpers.n3"),[]],
   ["ir79","--ir79-native-auto-gc-aslr-unwind",path.join(root,"examples","general_ir","native_auto_gc_recursive_roots.n3"),[]],
   ["ir79_graph","--ir79-native-auto-gc-aslr-unwind",path.join(root,"examples","general_ir","ir77_all_helpers.n3"),[]]
  ];
  const hashes=[];
  const sourceDir=path.join(work,"graph");fs.mkdirSync(sourceDir,{recursive:true});
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(sourceDir,"graphs"),{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general_ir","ir77_all_helpers.n3"),path.join(sourceDir,"main.n3"));
  cases[1][2]=path.join(sourceDir,"main.n3");
  cases[3][2]=path.join(sourceDir,"main.n3");
  for(const [tag,mode,src,args] of cases){
   const before=path.join(work,tag+"_old.exe"),after=path.join(work,tag+"_new.exe");
   for(const [compiler,out] of [[old,before],[next,after]]){
    const x=run(compiler,[mode,src,out],work);
    assert.equal(x.status,0,tag+" emit "+x.stderr);
   }
   assert.equal(sha(after),sha(before),tag+" previously qualified output bytes drifted");
   const a=run(after,args,work);
   assert.equal(a.status,0,tag+" runtime "+a.stdout+" "+a.stderr);
   hashes.push({tag,mode,sha256:sha(before),bytes:fs.statSync(after).size});
  }
  assert.equal(sha(old),oldhash);assert.equal(sha(gp),gphash);assert.equal(sha(gpzip),ziphash);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R43-IR80-predecessor-binary-parity-v1",
   checked_modes:["--ir43-native-tagged","--ir76-native-aslr-unwind","--ir79-native-auto-gc-aslr-unwind"],
   byte_identical_generated_PE:hashes,source_current_candidate_sha256:sha(next),
   preceding_compiler_sha256:oldhash,gp36_sha256:gphash,gp36_zip_sha256:ziphash};
  fs.writeFileSync(path.join(root,"build_general","unified","MACRO_A_R43_PREDECESSOR_PARITY_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.3] 4 byte-identical native PE files versus predecessor IR43, IR76 and IR79; GP36 frozen");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:7,retryDelay:100});}
});