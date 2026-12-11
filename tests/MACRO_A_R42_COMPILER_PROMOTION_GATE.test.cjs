"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto"),cp=require("node:child_process");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),target=path.join(build,"nod3c_unified.exe"),
 candidate=path.join(root,"build_general","r42_cmake_build","Release","nod3c_unified_r42.exe"),
 gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),gpzip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("R4.2 promote source-current compiler with immutable rollback, preserve frozen GP36",()=>{
 const current=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R42_CMAKE_CANDIDATE_GATE.json"),"utf8"));
 assert.equal(current.status,"PASS_RESTRICTED");
 const expected=current.source_current_candidate_sha256;
 assert.equal(sha(candidate),expected,"candidate changed after independent smoke");
 const gpBefore=sha(gp),zipBefore=sha(gpzip);
 const previous=sha(target),rollbackDir=path.join(root,"build_general","rollback");
 fs.mkdirSync(rollbackDir,{recursive:true});
 let rollbackPath=null;
 if(previous!==expected){
  rollbackPath=path.join(rollbackDir,"nod3c_unified_pre_R42_"+previous.slice(0,16)+".exe");
  if(fs.existsSync(rollbackPath))assert.equal(sha(rollbackPath),previous);
  else fs.copyFileSync(target,rollbackPath,fs.constants.COPYFILE_EXCL);
  assert.equal(sha(rollbackPath),previous,"rollback copy did not match original");
  assert.equal(sha(target),previous,"target changed during backup");
  const next=path.join(build,"nod3c_unified.r42_verified.tmp.exe");
  fs.copyFileSync(candidate,next);
  assert.equal(sha(next),expected);
  try{
   fs.copyFileSync(next,target);
   assert.equal(sha(target),expected,"candidate promotion did not persist");
  }catch(err){
   if(rollbackPath)fs.copyFileSync(rollbackPath,target);
   throw err;
  }finally{fs.rmSync(next,{force:true});}
 }
 const version=cp.spawnSync(target,["--version"],{cwd:root,windowsHide:true,encoding:"utf8",timeout:7000});
 assert.equal(version.status,0);assert.match(version.stdout,/1\.0 HOLD/);
 assert.equal(sha(gp),gpBefore);assert.equal(sha(gpzip),zipBefore);
 const receipt={schema:"NOD3-R42-source-current-Release-promotion-v1",status:"PASS_RESTRICTED",
  compiler_sha256:expected,previous_compiler_sha256:previous,rollback_path:rollbackPath,
  source_current_MSVC_Release:true,independent_candidate_pass:true,
  gp36_sha256:gpBefore,gp36_zip_sha256:zipBefore,stable_1_0:false};
 fs.writeFileSync(path.join(build,"MACRO_A_R42_COMPILER_PROMOTION_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
 console.log("[PASS R4.2 PROMOTION] compiler="+expected+" previous="+previous+" backup="+rollbackPath);
});