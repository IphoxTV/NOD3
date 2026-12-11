"use strict";
/* Confirm R4.2 Unicode guard is IR79-only; existing IR43 PE64
 * byte image must remain frozen for the original integrated fixture. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),
 cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const baselineExe=path.join(build,"nod3_tagged_integrated_demo.exe");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(e,args,cwd)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:14000,maxBuffer:1000000});
test("R4.2 old IR43 integrated PE bytes identical and frozen GP36 unchanged",()=>{
 const hashes={cc:sha(cc),gp:sha(gp),zip:sha(zip),integrated:sha(baselineExe)};
 const dir=path.join(build,"macro_a_r42_legacy_byte_parity");fs.mkdirSync(dir,{recursive:true});
 try{
  const out=path.join(dir,"historical.exe"),source=path.join(root,"examples","general_ir","native_tagged_integrated.n3");
  const r=run(cc,["--ir43-native-tagged",source,out],dir);
  assert.equal(r.status,0,r.stderr);
  assert.equal(sha(out),hashes.integrated,"legacy PE bytes drifted under IR79 Unicode guard");
  assert.equal(sha(cc),hashes.cc);assert.equal(sha(gp),hashes.gp);assert.equal(sha(zip),hashes.zip);
  const receipt={schema:"NOD3-R42-legacy-IR43-PE-parity-v1",status:"PASS_RESTRICTED",
   integrated_baseline_sha256:hashes.integrated,legacy_binary_byte_identical:true,
   compiler_sha256:hashes.cc,gp36_sha256:hashes.gp,gp36_zip_sha256:hashes.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R42_LEGACY_PE_PARITY_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.2] historical IR43 PE byte-identical, GP36 executable/ZIP unchanged");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:4,retryDelay:120});}
});