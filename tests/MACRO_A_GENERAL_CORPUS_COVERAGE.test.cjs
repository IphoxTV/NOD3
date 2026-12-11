"use strict";
/* One corpus-wide, compile-only audit of the REAL historical General examples.
 * Purpose: measure convergence, not claim full semantic equivalence.
 * The input corpus is copied recursively into an isolated temporary tree;
 * no sample is executed and the original project files cannot be modified.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const gp36=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),
      zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(args,cwd)=>cp.spawnSync(compiler,args,{cwd,encoding:"utf8",windowsHide:true,
 timeout:12000,maxBuffer:1500000});
const candidates=[
 "cli_summary","evaluation_order","graph_bridge","graph_gc_bridge",
 "hybrid_program","log_audit","mod_main","records",
 "recursive_and_collection","text_report"
];
test("N3TIR41: quantify shared-IR coverage across all real General examples",()=>{
 const original=path.join(root,"examples","general");
 const saved=candidates.map(n=>({name:n,hash:hash(path.join(original,n+".n3"))}));
 const frozenCompiler=hash(gp36),frozenZip=hash(zip);
 const workspace=path.join(build,"macro_a_general_corpus_gate");
 fs.mkdirSync(build,{recursive:true});
 fs.mkdirSync(workspace,{recursive:true});
 const examples=path.join(workspace,"examples");
 try{
  fs.cpSync(original,examples,{recursive:true});
  const observed=[];
  for(const name of candidates){
   const src=path.join(examples,name+".n3");
   const autoC=path.join(workspace,name+"_auto.c"),
         oldC=path.join(workspace,name+"_legacy.c");
   let r=run(["--general-auto",src,autoC],workspace);
   assert.equal(r.status,0,"auto compile "+name+" "+r.stdout+"\n"+r.stderr);
   const route=r.stderr.includes("backend=shared-ir")?"shared-ir":
               r.stderr.includes("backend=legacy-general")?"legacy-general":null;
   assert.ok(route,"backend identity missing "+name);
   const fallback=r.stderr.match(/IR rejected: ([^\r\n]+)/);
   r=run(["--general-legacy",src,oldC],workspace);
   assert.equal(r.status,0,"historical General rejected own sample "+name+" "+r.stdout+"\n"+r.stderr);
   if(route==="legacy-general")
    assert.equal(hash(autoC),hash(oldC),"fallback differs from oracle "+name);
   const entry={name,backend:route,reason:fallback?fallback[1]:null,
    c_source_byte_identical_to_legacy:hash(autoC)===hash(oldC),
    compiled_sources:true};
   if(route==="shared-ir"){
    const ir=run(["--ir36-ir",src],workspace);
    assert.equal(ir.status,0,"IR export missing "+name+" "+ir.stderr);
    const data=JSON.parse(ir.stdout);
    entry.schema=data.schema;
    entry.ir_ops=data.functions.reduce((n,f)=>n+f.ops.length,0);
   }
   observed.push(entry);
  }
  assert.deepEqual(saved,candidates.map(name=>({name,hash:hash(path.join(original,name+".n3"))})),
    "original source corpus changed");
  assert.equal(hash(gp36),frozenCompiler);
  assert.equal(hash(zip),frozenZip);
  const ir=observed.filter(x=>x.backend==="shared-ir").length;
  const legacy=observed.length-ir;
  const receipt={
   status:"PASS",sample_count:observed.length,
   supported_shared_ir:ir,fallback_legacy:legacy,coverage_fraction:ir/observed.length,
   comparison:"compile-only General corpus; no claim of runtime equivalence",
   samples:observed,compiler_sha256:hash(compiler),
   frozen_gp36_sha256:frozenCompiler,frozen_gp36_zip_sha256:frozenZip,
   corpus_original_unchanged:true,complete_parser_unified:false
  };
  fs.writeFileSync(path.join(build,"MACRO_A_GENERAL_CORPUS_COVERAGE.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] Historical General corpus: "+ir+"/"+observed.length+
    " shared IR; "+legacy+" explicit fallback(s); "+
    observed.map(x=>x.name+"="+x.backend).join(", "));
 }finally{
  fs.rmSync(workspace,{recursive:true,force:true,maxRetries:8,retryDelay:100});
 }
});
