"use strict";
/* N3TIR58 NO-GO acceptance. The experiment's two Windows A/B runs had
 * correct output but no stable performance gain; its machine-code path
 * was removed. Preserve the historical measurement receipt, and verify
 * that the active PE64 compiler uses N3TIR57 without the rejected branch.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const output=path.join(root,"build_general","unified");
const read=p=>fs.readFileSync(path.join(root,p),"utf8");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(path.join(root,p))).digest("hex");
test("N3TIR58 NO-GO: rejected indexed stack-root scan is absent from shipping compiler",()=>{
 const gc=read("src/nod3_ir45_gc.h");
 const index=read("src/nod3_ir57_gc_index.h");
 const emitter=read("src/nod3_ir43_tagged_emit.h");
 assert.ok(gc.includes("n57_gc_find_managed(c)"),"qualified indexed child lookup missing");
 assert.ok(gc.includes("n57_gc_index_prepare(c)"),"temporary index creation missing");
 assert.ok(gc.includes("n57_gc_index_release(c)"),"temporary index release missing");
 assert.ok(gc.includes("PHASE 1: mark direct stack roots per managed object"),
  "historical conservative root scan missing");
 assert.ok(!gc.includes("index_roots=jcc"),"rejected indexed-root branch still enabled");
 assert.ok(!gc.includes("n58_gc_mark_indexed_roots"),"rejected indexed-root call still enabled");
 assert.ok(!index.includes("static void n58_gc_mark_indexed_roots"),
  "rejected root machine-code emitter still in production header");
 assert.ok(emitter.includes('#include "nod3_ir57_gc_index.h"'));
 fs.mkdirSync(output,{recursive:true});
 const historicalFile=path.join(output,"MACRO_A_NATIVE_GC_ROOT_AB_GATE.json");
 const saved=fs.existsSync(historicalFile)?
  JSON.parse(fs.readFileSync(historicalFile,"utf8")):null;
 if(saved){
  assert.equal(saved.status,"PASS","historical A/B observables must have matched");
  assert.ok(saved.rows.some(x=>x.ratio_linear_to_indexed<1),
   "historical A/B no longer supports NO-GO conclusion");
 }
 const decision={
  schema:"N3TIR58-indexed-root-experiment-decision-v1",
  status:"PASS",decision:"NO_GO",
  experiment:"indexed per-stack-word root lookup",
  retained:"N3TIR57 temporary index for child lookup",
  rejected:"index lookup for root scanning",
  reason:"No repeatable process-time improvement; higher cost on largest first run",
  evidence:{
   first_run:{linear_ms:[70.917,180.446,349.666],
    indexed_ms:[66.741,171.109,915.779]},
   repeated_run:{linear_ms:[61.058,164.416,331.6],
    indexed_ms:[60.204,175.3,346.14]},
   workload_transient_iterations:[2000,10000,20000],
   unit:"Windows process wall-clock medians, not isolated GC CPU time"},
  code_removed:true,baseline_graph_tests_still_required:true,
  compiler_active_gc_sha256:sha("src/nod3_ir45_gc.h"),
  compiler_active_index_sha256:sha("src/nod3_ir57_gc_index.h"),
  historical_raw_AB_receipt:"MACRO_A_NATIVE_GC_ROOT_AB_GATE.json",
  next_priority:"Verify complete roots at future allocation safepoints before automatic GC",
  NOD3_1_0:"HOLD"
 };
 fs.writeFileSync(path.join(output,"MACRO_A_NATIVE_GC_ROOT_DECISION.json"),
  JSON.stringify(decision,null,2)+"\n");
 console.log("[PASS/NO-GO] N3TIR58 root-index experiment rejected; N3TIR57 remains active");
});
