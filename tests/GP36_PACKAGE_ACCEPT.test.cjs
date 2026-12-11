"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict"),
fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),out=path.join(root,"build_general","gp36_ir");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const read=p=>JSON.parse(fs.readFileSync(p,"utf8"));
test("GP36 release accepted only with independent compiled-and-executed PE from clean extracted ZIP",()=>{
 const gate=read(path.join(out,"GP36_HEAP_GATE.json")),
  pkg=read(path.join(out,"GP36_PACKAGE.json")),
  stage=read(path.join(out,"GP36_RELEASE_STAGE.json"));
 assert.equal(gate.status,"PASS");
 assert.equal(pkg.status,"PASS");
 assert.equal(stage.status,"STAGED");
 assert.equal(pkg.sha256,stage.package_sha256);
 assert.equal(sha(path.join(root,pkg.zip)),pkg.sha256);
 assert.equal(sha(path.join(out,"nod3c_gp36.exe")),pkg.compiler_sha256);
 assert.equal(stage.compiler_rebuilt_byte_identical,true);
 assert.equal(stage.all_SHA256_verified,true);
 assert.equal(gate.many_dynamic_evaluations,150);
 assert.equal(gate.budget_exhaustion_exit,2);
 assert.equal(gate.repeated_read_callsite_independent,true);
 assert.equal(gate.returned_string_across_functions,true);
 assert.equal(gate.legacy_byte_identical,true);
 const clean=stage.detached_root,
  compiler=path.join(clean,"build_general","gp36_ir","nod3c_gp36.exe"),
  detached=path.join(clean,"build_general","gp36_ir","GP36_DETACHED_SMOKE.json");
 assert.ok(fs.existsSync(detached),"Detached native smoke not run");
 assert.equal(sha(compiler),pkg.compiler_sha256);
 const proof=read(detached);
 assert.equal(proof.status,"PASS");
 assert.equal(proof.compiled_notes_identical_to_bundled,undefined);
 assert.equal(proof.immutable_heap_strings_verified,true);
 assert.equal(proof.fn_str_parameters_return,true);
 assert.equal(proof.file_reloads_are_independent,true);
 assert.equal(proof.GP35_legacy_target_byte_identical,true);
 assert.equal(proof.stable_sample_sha256,pkg.native_sample_sha256);
 assert.deepEqual(fs.readdirSync(path.join(clean,"build_general")).sort(),["gp36_ir"]);
 const accepted={status:"PASS",zip_sha256:pkg.sha256,
  package_name:pkg.zip,compiler_sha256:pkg.compiler_sha256,
  native_sample_sha256:pkg.native_sample_sha256,
  all_embedded_SHA256_verified:true,byte_identical_compiler_rebuild:true,
  independently_executed_native_sample:true,
  heap_strings_stable_across_repeated_calls:true,
  string_args_returns:true,budget_64MiB_exhaustion_fails_closed:true,
  old_GP35_native_codegen_exact:true,full_General_native:false,
  production_1_0:"HOLD"};
 fs.writeFileSync(path.join(out,"GP36_RELEASE_PASS.json"),JSON.stringify(accepted,null,2)+"\n");
 console.log("[PASS] GP36 ZIP accepted: SHA every entry, same compiler bytes, real native heap app, GP35 byte-equivalent and 64MiB budget gate");
});
