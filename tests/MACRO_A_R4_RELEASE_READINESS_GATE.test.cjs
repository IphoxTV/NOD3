"use strict";
/* Lightweight receipt integrity gate, NOT a substitute for rerunning its
 * constituent tests. tools/legacy-windows/RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat performs the replay. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),
 path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("R4 preview readiness: all required receipts same compiler, manifest matched, release 1.0 explicitly blocked",()=>{
 const immutable={compiler:sha(cc),GP36:sha(gp),GP36_zip:sha(zip)};
 const tasks=[
  ["R2D_CORPUS","MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.json","PASS"],
  ["R3C_ASLR_EXCEPTION","MACRO_A_R3C_IR76_COMBINED_ASLR_UNWIND_GATE.json","OPT_IN_GO_LIMITED"],
  ["R3D_HELPERS","MACRO_A_R3D_IR77_ALL_HELPERS_GATE.json","PASS_RESTRICTED"],
  ["R3E_DYNAMIC_SECTIONS","MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json","PASS_RESTRICTED"],
  ["R3F_PE_INTEGRITY","MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.json","PASS_RESTRICTED"],
  ["R3F2_ABI_BODY_UNWIND","MACRO_A_R3F2_GENERAL_FRAME_MATRIX_GATE.json","PASS_RESTRICTED"],
  ["R3F2_REAL_PRO_EPILOGUE","MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.json","PASS_RESTRICTED"],
  ["R3G_GC_ROOTS","MACRO_A_R3G_GC_ROOT_MATRIX_GATE.json","PASS_RESTRICTED"],
  ["R3G3_REAL_HEAP","MACRO_A_R3G3_NEAR_BUDGET_GATE.json","PASS_RESTRICTED"],
  ["R3G3_OOM_BUDGET","MACRO_A_R3G3_OOM_BOUNDARY_GATE.json","PASS_RESTRICTED"],
  ["R4_EXTRACTED_PREVIEW","MACRO_A_R4_PREVIEW_PACKAGE_GATE.json","PASS_RESTRICTED"],
  ["R3G2_COMBINED_AUTO_GC_ASLR_UNWIND","MACRO_A_R3G2_IR79_COMBINED_GATE.json","PASS_RESTRICTED"],
  ["R3G_SAFETY_CFG","MACRO_A_NATIVE_AUTO_GC_CFG_GATE.json","PASS"],
  ["R3G_RECURSIVE_STRESS","MACRO_A_NATIVE_AUTO_GC_R12_RECURSIVE_GATE.json","PASS"],
  ["R3G_GRAPH_STRESS","MACRO_A_R2D_GRAPH_AUTO_GC_STRESS_GATE.json","PASS"]
 ];
 const evidence={};
 for(const [name,file,status] of tasks){
  const p=path.join(build,file),j=JSON.parse(fs.readFileSync(p,"utf8"));
  assert.equal(j.status,status,name+" result");
  assert.equal(j.compiler_sha256,immutable.compiler,name+" compiler mismatch; rerun original gate");
  assert.equal(j.gp36_sha256,immutable.GP36,name+" frozen baseline mismatch");
  assert.equal(j.gp36_zip_sha256||j.zip_sha256,immutable.GP36_zip,name+" GP36 ZIP changed");
  evidence[name]={receipt:file,receipt_sha256:sha(p),status:j.status};
 }
 const e=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json")));
 const f=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.json")));
 const g=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3G_GC_ROOT_MATRIX_GATE.json")));
 const f2=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3F2_GENERAL_FRAME_MATRIX_GATE.json")));
 const real=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.json")));
 const g3=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3G3_NEAR_BUDGET_GATE.json")));
 const oom=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3G3_OOM_BOUNDARY_GATE.json")));
 const pkg=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R4_PREVIEW_PACKAGE_GATE.json")));
 const combined=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3G2_IR79_COMBINED_GATE.json")));
 const corpus=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.json")));
 const cfg=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_NATIVE_AUTO_GC_CFG_GATE.json")));
 const rec=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_NATIVE_AUTO_GC_R12_RECURSIVE_GATE.json")));
 const graph=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R2D_GRAPH_AUTO_GC_STRESS_GATE.json")));
 assert.equal(corpus.qualified_native_runtime,10);
 assert.equal(e.real_Windows_unwind_lookups,54);
 assert.equal(e.unwind_entries_at_max,55);
 assert.equal(f.corruptionVariants,8);
 assert.equal(g.results.length,3);
 assert.equal(f2.verified_general_unwind_cases,96);
 assert.deepEqual(f2.frame_sizes,[64,96,144,240]);
 assert.equal(real.real_INT3_total,60);
 assert.equal(real.real_INT3_prologue_sites,32);
 assert.equal(real.real_INT3_epilogue_sites,28);
 assert.deepEqual(real.frames_verified,[64,96,144,240]);
 assert.equal(g3.retained_lists,145);
 assert.equal(g3.minimum_charged_bytes,45000000);
 assert.equal(g3.results.length,2);
 assert.equal(oom.target_budget_bytes,67108864);
 assert.equal(oom.process_exit_code,2);
 assert.equal(oom.no_new_files_after_failure,true);
 assert.equal(oom.process_crash_observed,false);
 assert.equal(cfg.mutated_compiler_rejected_unsafe_marker,true);
 assert.ok(cfg.verified_reachable_safepoints>=3);
 assert.equal(rec.depth,24);assert.equal(rec.allocations,88000);
 assert.equal(graph.graph_result_maps_retained,true);
 assert.equal(combined.all_helpers_unwind_entries,26);
 assert.equal(combined.small_general_C11_parity_cases,3);
 assert.equal(combined.Windows_rebased_loader_all_entries,true);
 assert.equal(combined.real_gc_INT3_sites,2);
 assert.equal(combined.real_graph_INT3_sites,2);
 assert.equal(pkg.experimental_IR79_combined_compiled_and_ran_unpacked,true);
 assert.equal(pkg.native_compiler_runs_unpacked,true);
 assert.equal(pkg.native_executable_runs_unpacked,true);
 assert.equal(pkg.reproducible_zip_bit_identical_qualified,true);
 assert.equal(pkg.archive_rejects_traversal_and_duplicate_entries,true);
 assert.equal(pkg.historical_preview_checksum_preserved,true);
 const releaseDir=path.join(root,"build_general","release");
 assert.ok(path.normalize(pkg.artifact).toLowerCase().startsWith(path.normalize(releaseDir+path.sep).toLowerCase()));
 assert.equal(sha(pkg.artifact),pkg.sha256,"ZIP checksum changed after packaging");
 const run=cp.spawnSync(cc,["--version"],{cwd:root,encoding:"utf8",windowsHide:true,timeout:5000});
 assert.equal(run.status,0);
 assert.match(run.stdout,/1\.0 HOLD/);
 const blocked=[
  "ASLR/DIR64 policy for future absolute VAs is not certified",
  "General body unwind 96 synthetic and 60 real prologue/epilogue INT3 PASS; full SEH/all-site exception handling remains unqualified",
  "IR79 integrates auto-GC with ASLR+unwind experimentally, but all roots/fault paths and default qualification are still open",
  "Live heap >45MB and controlled >64MiB OOM PASS; in-process allocation recovery, all GC safepoints, hostile I/O and Unicode paths unqualified",
  "Cold Windows machine without any developer components not tested",
  "Linux/macOS current-source matrix not executed",
  "Stable version/API contract and public redistribution license absent"
 ];
 const receipt={schema:"NOD3-R4-preview-readiness-matrix-v2",status:"PREVIEW_ACCEPTED_RESTRICTED",
  stable_1_0:"NO_GO",blocked,compiler_sha256:immutable.compiler,gp36_sha256:immutable.GP36,
  gp36_zip_sha256:immutable.GP36_zip,evidence,release_artifact:pkg.artifact,
  release_sha256:pkg.sha256,same_compiler_receipts_verified:true,
  receipts_replay_performed_by_this_gate:false,
  performance_benchmarks_qualified:false,cross_platform_reverified:false};
 fs.writeFileSync(path.join(build,"NOD3_R4_RELEASE_READINESS_MATRIX.json"),JSON.stringify(receipt,null,2)+"\n");
 console.log("[PASS PREVIEW, NO-GO 1.0] "+tasks.length+" current-compiler receipts; R3E 54+55, IR79 26, R3F 96 synthetic+60 real INT3, R3G 145 retained lists+OOM, R4 deterministic ZIP "+pkg.sha256.slice(0,16));
});