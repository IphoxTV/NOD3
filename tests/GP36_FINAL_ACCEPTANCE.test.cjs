"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict"),
fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","gp36_ir"),
archiveRoot=path.resolve(root,"..","_NOD3_ARCHIVE");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const read=p=>JSON.parse(fs.readFileSync(p,"utf8"));
const receipt=n=>read(path.join(build,n+".json"));
function inventory(p){
 const s=fs.lstatSync(p);
 assert.ok(!s.isSymbolicLink(),"Unexpected junction or symlink "+p);
 if(s.isFile())return {files:1,bytes:s.size};
 assert.ok(s.isDirectory(),"Unexpected filesystem node "+p);
 let files=0,bytes=0;
 for(const name of fs.readdirSync(p)){
  const x=inventory(path.join(p,name));files+=x.files;bytes+=x.bytes;
 }return {files,bytes};
}
test("GP36 final: isolated compiler rebuild, stable native heap and budget, old GP35 exact, 994 archived SHA files, one active compiler",()=>{
 const pass=receipt("GP36_RELEASE_PASS"),gate=receipt("GP36_HEAP_GATE"),
  pkg=receipt("GP36_PACKAGE"),archive=receipt("GP36_ARCHIVE_RECEIPT"),
  stage=receipt("GP36_RELEASE_STAGE");
 for(const r of [pass,gate,pkg,archive])assert.equal(r.status,"PASS");
 assert.equal(stage.status,"STAGED");
 assert.equal(gate.many_dynamic_evaluations,150);
 assert.equal(gate.budget_exhaustion_exit,2);
 assert.equal(gate.returned_string_across_functions,true);
 assert.equal(gate.old_references_unchanged,true);
 assert.equal(gate.repeated_read_callsite_independent,true);
 assert.equal(gate.legacy_byte_identical,true);
 assert.equal(pass.byte_identical_compiler_rebuild,true);
 assert.equal(pass.independently_executed_native_sample,true);
 assert.equal(pass.old_GP35_native_codegen_exact,true);
 assert.equal(pass.zip_sha256,pkg.sha256);
 assert.equal(pkg.sha256,sha(path.join(root,pkg.zip)));
 assert.equal(pkg.compiler_sha256,sha(path.join(build,"nod3c_gp36.exe")));
 assert.equal(pkg.native_sample_sha256,sha(path.join(build,"stable_strings.exe")));
 assert.equal(pkg.entries,65);
 assert.equal(pkg.bytes,fs.statSync(path.join(root,pkg.zip)).size);
 assert.equal(archive.old_items,12);
 assert.equal(archive.file_count,19);
 assert.equal(archive.bytes,864188);
 assert.equal(archive.every_file_SHA256_verified,true);
 assert.equal(archive.no_files_deleted,true);
 const stagePath=path.join(build,"gp36_isolated");
 assert.equal(stage.stage,stagePath);
 if(fs.existsSync(stagePath)){
  assert.equal(fs.readFileSync(path.join(stagePath,".gp36_owned"),"utf8"),"GP36-OWNED-STAGE\n");
  fs.rmSync(stagePath,{recursive:true,force:true,maxRetries:12,retryDelay:150});
 }
 const scratch=path.join(root,"build_general","gp36_heap");
 if(fs.existsSync(scratch)){
  assert.deepEqual(fs.readdirSync(scratch),["gp36_bootstrap.cmd"]);
  assert.ok(fs.readFileSync(path.join(scratch,"gp36_bootstrap.cmd"),"utf8").includes("tools/legacy-windows/BUILD_GP36_WINDOWS.bat"));
  fs.rmSync(path.join(scratch,"gp36_bootstrap.cmd"));
  fs.rmdirSync(scratch);
 }
 let removedObjects=0;
 for(const name of ["nod3c_gp36_entry.obj","nod3_typed_ir.obj"]){
  const p=path.join(build,name);
  if(fs.existsSync(p)){
   assert.ok(fs.lstatSync(p).isFile()&&!fs.lstatSync(p).isSymbolicLink());
   fs.rmSync(p);removedObjects++;
  }
 }
 assert.deepEqual(fs.readdirSync(path.join(root,"build_general")).sort(),["gp36_ir"]);
 const groups=[
  ["NOD3_GP22_TO_GP28_20261116_CLEAN",796],
  ["NOD3_GP29_ONESHOT_20261116",2],
  ["NOD3_GP29_RETIRED_20261116",28],
  ["NOD3_GP30_RETIRED_GP31_STAGE_20261116",36],
  ["NOD3_GP31_RETIRED_GP32_20261116",31],
  ["NOD3_GP32_RETIRED_GP33_20261116",25],
  ["NOD3_GP33_RETIRED_GP34_20261116",36],
  ["NOD3_GP34_RETIRED_GP35_20261116",21],
  ["NOD3_GP35_RETIRED_GP36_20261117",19]
 ];
 let checked=0;
 const evidence={};
 for(const [folder,expected] of groups){
  const base=path.join(archiveRoot,folder),manifestFile=path.join(base,"MANIFEST_SHA256.json");
  const manifest=read(manifestFile);
  assert.equal(manifest.files.length,expected,folder);
  let bytes=0;
  for(const item of manifest.files){
   const rel=item.relative||item.rel;
   assert.ok(rel&&!path.isAbsolute(rel),"Invalid archived relative path "+rel);
   const file=path.resolve(base,...rel.replace(/\\/g,"/").split("/"));
   assert.ok(file.startsWith(base+path.sep),"Archived path traversal "+rel);
   assert.ok(fs.existsSync(file),"Missing archived entry "+rel);
   assert.equal(sha(file),item.sha256,"Archived hash failure "+rel);
   const n=fs.statSync(file).size;
   if(item.size!==undefined)assert.equal(n,item.size);
   if(item.bytes!==undefined)assert.equal(n,item.bytes);
   bytes+=n;checked++;
  }
  evidence[folder]={files:expected,bytes,manifest_sha256:sha(manifestFile)};
 }
 assert.equal(checked,994);
 assert.equal(evidence["NOD3_GP35_RETIRED_GP36_20261117"].manifest_sha256,archive.manifest_sha256);
 assert.deepEqual(fs.readdirSync(path.join(root,"src")).sort(),[
  "nod3c.c","nod3c_gp36_entry.c","nod3_general_frontend.h",
  "nod3_ir30_core.h","nod3_ir30_emit.h","nod3_ir31_core.h",
  "nod3_ir31_emit.h","nod3_ir32_opt.h","nod3_ir33_vreg.h",
  "nod3_ir34_io.h","nod3_ir35_native_text.h",
  "nod3_ir35_text_frontend.h","nod3_ir36_heap.h",
  "nod3_native_pe64_gp29.c","nod3_typed_ir.c","nod3_typed_ir.h"].sort());
 for(const rel of ["BUILD_GP35_WINDOWS.bat","src/nod3c_gp35_entry.c",
  "build_general/gp35_ir","NOD3_GP35_NATIVE_TEXT_WINDOWS.zip"]){
  assert.ok(!fs.existsSync(path.join(root,rel)),"Retired GP35 file still active "+rel);
 }
 for(const rel of ["README.md","docs/history/PROJECT_CURRENT_STATUS.md","docs/history/GP36_RELEASE_REPORT.md",
  "tools/legacy-windows/BUILD_GP36_WINDOWS.bat","examples/gp36_native/stable_strings.n3",
  "examples/gp36_native/RUN_STABLE_STRINGS_WINDOWS.bat",
  "tests/GP36_HEAP_GATE.test.cjs","tests/GP36_DETACHED_SMOKE.test.cjs",
  "tests/GP36_RELEASE_STAGE.test.cjs","tests/GP36_PACKAGE_ACCEPT.test.cjs",
  "tests/gp36_package.py"]){
  assert.ok(fs.existsSync(path.join(root,rel)),"Missing GP36 asset "+rel);
 }
 const before=inventory(root);
 const report={status:"PASS",checkpoint:"GP36 native immutable process-lifetime heap strings",
  active_workspace:root,active_build:"gp36_ir",
  current_compiler_bytes:fs.statSync(path.join(build,"nod3c_gp36.exe")).size,
  current_native_example_bytes:fs.statSync(path.join(build,"stable_strings.exe")).size,
  compiler_sha256:pkg.compiler_sha256,
  zip:{name:pkg.zip,bytes:pkg.bytes,entries:pkg.entries,sha256:pkg.sha256,
   source_rebuild_byte_identical:true,detached_real_native_test:true},
  qualified:{string_args_and_returns:true,snapshots_stable_during_loop:true,
   repeated_file_reads_independent:true,allocations_bounded_to_64MiB:true,
   heap_budget_exhaustion_exit:2,GP35_PE_byte_identical:true},
  archived_history_files_SHA256_verified:checked,archive_groups:evidence,
  removed_owned_build_intermediates:removedObjects,
  active_file_count_estimate:before.files+1,
  known_limits:["HeapAlloc without HeapFree or GC, memory only released at process exit",
   "Max 32767 bytes per dynamic string and 64 MiB nominal allocations per process",
   "No native General list/map, complete Unicode semantics or arbitrary file paths",
   "No PE relocations/ASLR, Win64 unwind or security production qualification",
   "PE code buffer capped at 32768 bytes; no Linux ELF64/self-hosting",
   "No performance leadership over independently optimized C demonstrated"],
  verdict:"GP36 GO experimental stable heap strings; NOD3 1.0 HOLD"};
 fs.writeFileSync(path.join(build,"GP36_FINAL_ACCEPTANCE.json"),JSON.stringify(report,null,2)+"\n");
 console.log("[PASS] GP36 FINAL: heap values stable, str params/returns, budget controlled, GP35 old machine-code exact, isolated PE64 sample, "+checked+" archived SHA files");
 console.log("[BUILD] only GP36, compiler "+report.current_compiler_bytes+" B; sample "+report.current_native_example_bytes+" B");
 console.log("[ZIP] "+pkg.zip+" "+pkg.bytes+" bytes / "+pkg.entries+" entries SHA256 "+pkg.sha256);
 console.log("[VERDICT] GO experimental native heap; NOD3 1.0 HOLD");
});
