"use strict";
/* R4.2 active receipt-only acceptance. Do not confuse with a replay:
 * tools/legacy-windows/RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat replays selected gates.
 * R4.1 matrix is historical and intentionally kept immutable. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),
 path=require("node:path"),crypto=require("node:crypto"),cp=require("node:child_process");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),
 release=path.join(root,"build_general","release");
const cc=path.join(build,"nod3c_unified.exe"),
 gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
 gpzip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
test("R4.2 latest source-current compiler and Unicode-safe private preview: 14 receipts, no 1.0 promotion",()=>{
 const hashes={cc:sha(cc),gp:sha(gp),zip:sha(gpzip)};
 const checks=[
  ["SOURCE_CANDIDATE","MACRO_A_R42_CMAKE_CANDIDATE_GATE.json","PASS_RESTRICTED"],
  ["PROMOTION_WITH_ROLLBACK","MACRO_A_R42_COMPILER_PROMOTION_GATE.json","PASS_RESTRICTED"],
  ["UNICODE_GUARD","MACRO_A_R42_UNICODE_FAIL_CLOSED_GATE.json","PASS_RESTRICTED"],
  ["IR79_FILE_CAP_AND_UTF8_CONTENT","MACRO_A_R42_FILE_CAP_CONTRACT_GATE.json","PASS_RESTRICTED"],
  ["LEGACY_IR43_BINARY","MACRO_A_R42_LEGACY_PE_PARITY_GATE.json","PASS_RESTRICTED"],
  ["R4_2_PACKAGING","MACRO_A_R42_PREVIEW_PACKAGE_GATE.json","PASS_RESTRICTED"],
  ["R2D_CORPUS_10","MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.json","PASS"],
  ["R3F_PE_INTEGRITY","MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.json","PASS_RESTRICTED"],
  ["R3D_UNWIND_HELPERS","MACRO_A_R3D_IR77_ALL_HELPERS_GATE.json","PASS_RESTRICTED"],
  ["R3G2_INTEGRATED_IR79","MACRO_A_R3G2_IR79_COMBINED_GATE.json","PASS_RESTRICTED"],
  ["R3F2_REAL_PRO_EPILOGUE","MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.json","PASS_RESTRICTED"],
  ["R3F2_SYNTHETIC_FRAMES","MACRO_A_R3F2_GENERAL_FRAME_MATRIX_GATE.json","PASS_RESTRICTED"],
  ["R2B2_LEGACY_TRY_FILE","MACRO_A_NATIVE_TRY_FILE_R2B2_BOUNDARIES_GATE.json","PASS"],
  ["R3G3_CONTROLLED_OOM","MACRO_A_R3G3_OOM_BOUNDARY_GATE.json","PASS_RESTRICTED"]
 ];
 const evidence={};
 for(const [id,name,expected] of checks){
  const filename=path.join(build,name);
  const j=JSON.parse(fs.readFileSync(filename,"utf8"));
  assert.equal(j.status,expected,id+" status");
  assert.equal(j.compiler_sha256,hashes.cc,id+" stale receipt compiler");
  assert.equal(j.gp36_sha256,hashes.gp,id+" baseline GP36 exe mismatch");
  assert.equal(j.gp36_zip_sha256||j.zip_sha256,hashes.zip,id+" baseline GP36 ZIP mismatch");
  evidence[id]={receipt:name,receipt_sha256:sha(filename),status:j.status};
 }
 const candidate=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R42_CMAKE_CANDIDATE_GATE.json"),"utf8"));
 for(const [relative,expected] of Object.entries(candidate.source_sha256))
  assert.equal(sha(path.join(root,...relative.split("/"))),expected,
   "Source changed after source-current compiler build: "+relative);
 const promotion=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R42_COMPILER_PROMOTION_GATE.json"),"utf8"));
 assert.equal(promotion.compiler_sha256,hashes.cc);
 assert.ok(promotion.rollback_path&&fs.existsSync(promotion.rollback_path),"compiler rollback not accessible");
 assert.equal(sha(promotion.rollback_path),promotion.previous_compiler_sha256);
 const unicode=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R42_UNICODE_FAIL_CLOSED_GATE.json"),"utf8"));
 assert.equal(unicode.no_mojibake_creation,true);
 assert.equal(unicode.invalid_path_maps_from_try_read_write_atomic_lock,true);
 assert.equal(unicode.pre_existing_unicode_files_unchanged,true);
 assert.equal(unicode.full_unicode_path_support,false);
 const filecap=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R42_FILE_CAP_CONTRACT_GATE.json"),"utf8"));
 assert.equal(filecap.utf8_text_content_atomic_file_roundtrip,true);
 assert.equal(filecap.exact_native_text_read_bytes,32768);
 assert.equal(filecap.oversize_native_text_bytes,32769);
 assert.equal(filecap.no_truncation,true);
 const pkg=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R42_PREVIEW_PACKAGE_GATE.json"),"utf8"));
 const name="NOD3_R4_2_NATIVE_PREVIEW_WIN64.zip",full=path.join(release,name);
 assert.equal(path.normalize(pkg.artifact).toLowerCase(),path.normalize(full).toLowerCase());
 assert.equal(sha(full),pkg.sha256);
 assert.equal(pkg.payload_files.find(x=>x.name==="nod3c.exe").sha256,hashes.cc);
 assert.equal(pkg.unicode_guard_compiled_and_ran_unpacked,true);
 assert.equal(pkg.nonascii_filename_fail_closed,true);
 assert.equal(pkg.reproducible_zip_bit_identical_qualified,true);
 assert.equal(pkg.prior_R4_1_checksum_preserved,true);
 assert.equal(pkg.historical_preview_checksum_preserved,true);
 assert.equal(fs.readFileSync(path.join(release,"NOD3_R4_2_NATIVE_PREVIEW_WIN64_SHA256.txt"),"utf8").trim(),
  pkg.sha256+"  "+name);
 for(const previous of ["NOD3_R4_1_NATIVE_PREVIEW_WIN64","NOD3_R3G2_NATIVE_PREVIEW_WIN64"]){
  const f=path.join(release,previous+".zip");
  assert.equal(fs.readFileSync(path.join(release,previous+"_SHA256.txt"),"utf8").trim(),
   sha(f)+"  "+previous+".zip","historic ZIP checksum drift "+previous);
 }
 const corpus=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE.json"),"utf8"));
 const pe=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3F_PE_IMAGE_INTEGRITY_GATE.json"),"utf8"));
 const combined=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3G2_IR79_COMBINED_GATE.json"),"utf8"));
 const frame=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.json"),"utf8"));
 const oom=JSON.parse(fs.readFileSync(path.join(build,"MACRO_A_R3G3_OOM_BOUNDARY_GATE.json"),"utf8"));
 assert.equal(corpus.qualified_native_runtime,10);
 assert.equal(pe.corruptionVariants,8);
 assert.equal(combined.all_helpers_unwind_entries,26);
 assert.equal(frame.real_INT3_total,60);
 assert.equal(oom.process_exit_code,2);assert.equal(oom.process_crash_observed,false);
 const version=cp.spawnSync(cc,["--version"],{cwd:root,encoding:"utf8",windowsHide:true,timeout:5000});
 assert.equal(version.status,0);assert.match(version.stdout,/1\.0 HOLD/);
 const blocked=[
  "IR79 rejects non-ASCII UTF-8 filenames until qualified WinAPI-W path conversion; Unicode filenames not supported",
  "Historical IR43 CreateFileA can still produce mojibake filenames; do not use it for non-ASCII paths",
  "Native read_text and try_read_text remain limited to 32KiB, unlike General C11",
  "All-path Win64 ABI/SEH and GC root completeness/OOM recovery are not qualified",
  "No trusted sandbox for untrusted NOD3 programs; external Windows clean-host validation missing",
  "Same-revision Linux/macOS C11 tests, public API contract and release license still missing"
 ];
 const receipt={schema:"NOD3-R42-preview-readiness-matrix-v1",status:"PREVIEW_ACCEPTED_RESTRICTED",
  stable_1_0:"NO_GO",compiler_sha256:hashes.cc,gp36_sha256:hashes.gp,gp36_zip_sha256:hashes.zip,
  source_snapshot_checked:true,protected_rollback_available:true,
  evidence,selected_receipts:checks.length,release_artifact:full,release_sha256:pkg.sha256,
  previous_R4_1_matrix_historical:true,blocked,
  receipts_replay_performed_by_this_gate:false,cross_platform_reverified:false};
 fs.writeFileSync(path.join(build,"NOD3_R42_RELEASE_READINESS_MATRIX.json"),JSON.stringify(receipt,null,2)+"\n");
 console.log("[PASS R4.2, NO-GO 1.0] "+checks.length+" same-compiler receipts; Unicode guard, UTF-8 file contents, 10/10 corpus, 8 PE corruptions, 26 unwind, 60 real INT3, controlled OOM; ZIP "+pkg.sha256.slice(0,16));
});