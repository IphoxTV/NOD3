"use strict";
/* R2.C: observational audit on the exact ten frozen General sources.
 * This is NOT a proof of runtime parity or a product GO. Rejections must
 * preserve an existing EXE output (fail-closed). No original source touched.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const names=["cli_summary","evaluation_order","graph_bridge","graph_gc_bridge","hybrid_program","log_audit","mod_main","records","recursive_and_collection","text_report"];
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(args,cwd)=>cp.spawnSync(cc,args,{cwd,encoding:"utf8",windowsHide:true,timeout:12000,maxBuffer:900000});
test("R2.C native PE64 corpus qualification: ten unmodified General sources, pass/fail/diagnostics",()=>{
 const baselines={compiler:sha(cc),gp:sha(gp),zip:sha(zip)},orig=path.join(root,"examples","general");
 const corpusHashes=names.map(n=>({name:n,sha256:sha(path.join(orig,n+".n3"))}));
 const work=path.join(build,"macro_a_r2c_native_corpus_audit");
 fs.mkdirSync(work,{recursive:true});
 try{
  const corpus=path.join(work,"corpus");fs.cpSync(orig,corpus,{recursive:true});
  const results=[];
  for(const name of names){
   const source=path.join(corpus,name+".n3");
   const exe=path.join(work,name+".exe");
   const marker=Buffer.from("NOD3_R2C_PRESERVE_OLD_TARGET_"+name);
   fs.writeFileSync(exe,marker);
   const r=run(["--ir43-native-tagged",source,exe],work);
   assert.ok(!r.error&&!r.signal,name+" execution failure "+r.error+" signal "+r.signal);
   const status=r.status,diagnostic=(r.stderr+"\n"+r.stdout).trim().slice(0,1500);
   const changed=sha(exe)!==crypto.createHash("sha256").update(marker).digest("hex");
   assert.ok(status===0||status===2,name+" unexpected compiler exit "+status+" "+diagnostic);
   if(status===0)assert.ok(changed&&fs.readFileSync(exe).subarray(0,2).toString("ascii")==="MZ",name+" success without real PE");
   else assert.ok(!changed,name+" failed compile overwrote old EXE");
   results.push({name,source_sha256:sha(source),status:status===0?"PE_COMPILED":"REJECTED",
    exit_code:status,diagnostic,pe_sha256:status===0?sha(exe):null,old_output_preserved:status!==0});
  }
  assert.deepEqual(names.map(name=>({name,sha256:sha(path.join(orig,name+".n3"))})),corpusHashes,"original sources mutated");
  assert.deepEqual([sha(cc),sha(gp),sha(zip)],[baselines.compiler,baselines.gp,baselines.zip],"frozen compiler/toolchain changed");
  const compiled=results.filter(x=>x.status==="PE_COMPILED").length;
  const receipt={status:"AUDIT_COMPLETE",schema:"NOD3-R2C-native-General-corpus-compile-v1",
   date:"2026-11-19",scope:"ten original General applications, direct native-tagged PE64, no source modifications",
   source_count:names.length,compiled,not_compiled:names.length-compiled,
   qualified_native_runtime:0,output_preserved_on_rejection:true,
   compiler_sha256:baselines.compiler,gp36_sha256:baselines.gp,gp36_zip_sha256:baselines.zip,sources:results};
  fs.writeFileSync(path.join(build,"MACRO_A_R2C_NATIVE_GENERAL_CORPUS_AUDIT.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[R2.C] native PE64 compile "+compiled+"/"+names.length+" real General examples");
  for(const e of results)console.log("["+e.status+"] "+e.name+" "+(e.diagnostic||"compiled").replace(/\r?\n/g," | ").slice(0,290));
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:100});}
});