"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const receipt=path.join(build,"MACRO_A_GENERAL_CORPUS_RUNTIME_GATE.json");
const names=["graph_bridge","graph_gc_bridge","hybrid_program"];
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const hs=s=>crypto.createHash("sha256").update(s.replace(/\r\n/g,"\n")).digest("hex");
const run=(file,args,cwd,t=18000)=>cp.spawnSync(file,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R2.D native PE64 graph runtime vs previously verified dual-C11 application oracle",()=>{
 const oracle=JSON.parse(fs.readFileSync(receipt,"utf8"));
 assert.equal(oracle.status,"PASS");assert.equal(oracle.corpus_examples,10);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r2d_graph_runtime");
 fs.mkdirSync(work,{recursive:true});
 try{
  fs.cpSync(path.join(root,"examples","general"),path.join(work,"corpus"),{recursive:true});
  const sources=[];
  for(const name of names){
   const file=path.join(root,"examples","general",name+".n3");
   sources.push({name,sha256:sha(file)});
  }
  const samples=[];
  for(const name of names){
   const src=path.join(work,"corpus",name+".n3"),exe=path.join(work,name+".exe"),cwd=path.join(work,"run_"+name);
   fs.mkdirSync(cwd,{recursive:true});
   let r=run(cc,["--ir43-native-tagged",src,exe],work);
   assert.equal(r.status,0,name+" native compile "+r.stdout+"\n"+r.stderr);
   r=run(exe,[],cwd,18000);
   const ref=oracle.results.find(x=>x.name===name);
   assert.ok(ref);
   const stdout_hash=hs(r.stdout||"");
   const files=fs.readdirSync(cwd).sort().map(f=>({name:f,bytes:fs.statSync(path.join(cwd,f)).size,sha256:sha(path.join(cwd,f))}));
   const parity={exit:r.status===ref.exit_code,stdout:stdout_hash===ref.stdout_sha256,files:JSON.stringify(files)===JSON.stringify(ref.file_effects)};
   samples.push({name,exit:r.status,signal:r.signal,timed_out:!!r.error,
    parity,qualified:parity.exit&&parity.stdout&&parity.files,
    stdout_hash,stdout:(r.stdout||"").replace(/\r\n/g,"\n").slice(0,850),
    stderr:(r.stderr||"").slice(0,600),native_pe_sha256:sha(exe)});
  }
  const qualified=samples.filter(s=>s.qualified).length;
  const data={status:qualified===names.length?"PASS":"PARTIAL",schema:"NOD3-R2D-graph-runtime-oracle-v1",
   graph_apps:names.length,qualified,comparison:"actual native runtime vs historical dual-C11 verified receipt",
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,sources:samples};
  fs.writeFileSync(path.join(build,"MACRO_A_R2D_NATIVE_GRAPH_RUNTIME_GATE.json"),JSON.stringify(data,null,2)+"\n");
  assert.deepEqual(sources,names.map(name=>({name,sha256:sha(path.join(root,"examples","general",name+".n3"))})));
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  console.log("[R2.D] graph native "+qualified+"/"+names.length+" exact dual-C11 runtime parity");
  for(const s of samples)console.log("["+ (s.qualified?"PARITY":"MISMATCH")+"] "+s.name+
   " exit="+s.exit+" stdout="+s.parity.stdout+" file="+s.parity.files+
   " text="+JSON.stringify(s.stdout)+" stderr="+JSON.stringify(s.stderr));
  assert.equal(qualified,names.length,"native graph runtime mismatch; see receipt");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});