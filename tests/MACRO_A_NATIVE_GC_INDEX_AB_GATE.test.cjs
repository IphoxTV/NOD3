"use strict";
/* N3TIR57 — controlled A/B of the native GC exact-address lookup index.
 * Two isolated compiler builds, same source other than index threshold.
 * Baseline forces linear fallback with a high threshold. New compiler
 * creates a temporary hash index when the allocation count qualifies.
 * Both emit PE64 without external linker and execute the same programs.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const outDir=path.join(root,"build_general","unified");
const compiler=path.join(outDir,"nod3c_unified.exe");
const indexSource=path.join(root,"src","nod3_ir57_gc_index.h");
const gcSource=path.join(root,"src","nod3_ir45_gc.h");
const frozen=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const release=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,timeout=20000)=>{
 const t=process.hrtime.bigint();
 const x=cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
 return {...x,ms:Number(process.hrtime.bigint()-t)/1e6};
};
const median=a=>[...a].sort((x,y)=>x-y)[Math.floor(a.length/2)];
const golden=["true","true","true","true","true","true","true","1","2","alive",
 "true","alive","2",""].join("\n");
test("N3TIR57 exact-address index vs forced linear fallback, cyclic deep heap, stable GP36",()=>{
 assert.ok(vc,"MSVC x64 build tools unavailable");
 assert.ok(fs.existsSync(compiler),"unified compiler missing");
 fs.mkdirSync(outDir,{recursive:true});
 const prior={compiler:sha(compiler),gc:sha(gcSource),index:sha(indexSource),
  gp36:sha(frozen),zip:sha(release)};
 const temp=path.join(outDir,"macro_a_native_gc_index_ab");
 fs.mkdirSync(temp,{recursive:true});
 try{
  function buildVariant(name,linear){
   const dest=path.join(temp,name);
   fs.mkdirSync(dest,{recursive:true});
   fs.cpSync(path.join(root,"src"),path.join(dest,"src"),{recursive:true});
   fs.cpSync(path.join(root,"include"),path.join(dest,"include"),{recursive:true});
   fs.copyFileSync(path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"),
    path.join(dest,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"));
   if(linear){
    const h=path.join(dest,"src","nod3_ir57_gc_index.h");
    let s=fs.readFileSync(h,"utf8");
    assert.equal(s.split("#define N57_GC_INDEX_MIN_OBJECTS 4096u").length,2,
     "baseline index opt-out must be exact");
    s=s.replace("#define N57_GC_INDEX_MIN_OBJECTS 4096u",
     "#define N57_GC_INDEX_MIN_OBJECTS 4294967295u");
    fs.writeFileSync(h,s);
   }
   const script=path.join(dest,"bootstrap.cmd");
   fs.writeFileSync(script,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(dest,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"].join("\r\n")+"\r\n");
   const r=run("cmd.exe",["/d","/c",script],dest,29000);
   assert.equal(r.status,0,name+" compiler "+r.stdout+"\n"+r.stderr);
   const exe=path.join(dest,"build_general","unified","nod3c_unified.exe");
   assert.ok(fs.existsSync(exe),name+" compiler not produced");
   return {exe,sha256:sha(exe),index_sha256:sha(path.join(dest,"src","nod3_ir57_gc_index.h"))};
  }
  const old=buildVariant("forced_linear",true);
  const updated=buildVariant("temp_index",false);
  const template=fs.readFileSync(path.join(root,"examples","general_ir","native_gc_deep_graph.n3"),"utf8");
  const rows=[];
  for(const churn of [2000,10000,20000]){
   const src=template.replace("churn(10000)","churn("+churn+")");
   const input=path.join(temp,"deep_"+churn+".n3");
   fs.writeFileSync(input,src);
   const row={transient_iterations:churn};
   for(const [label,variant]of [["linear",old],["indexed",updated]]){
    const program=path.join(temp,label+"_"+churn+".exe");
    const build=run(variant.exe,["--ir43-native-tagged",input,program],temp,12000);
    assert.equal(build.status,0,label+" "+churn+" compiler "+build.stderr);
    const samples=[];
    for(let sample=0;sample<4;sample++){
     const result=run(program,[],temp,20000);
     assert.equal(result.status,0,label+" "+churn+" native exit "+result.signal+" "+result.stderr);
     assert.equal(norm(result.stdout),golden,
      label+" "+churn+" cyclic graph observable mismatch");
     if(sample>0)samples.push(Math.round(result.ms*1000)/1000);
    }
    row[label]={wall_median_ms:median(samples),samples_ms:samples,
     executable_sha256:sha(program),exe_bytes:fs.statSync(program).size};
   }
   row.ratio_linear_to_indexed=Number((row.linear.wall_median_ms/
    row.indexed.wall_median_ms).toFixed(3));
   rows.push(row);
   console.log("[GC A/B] transient="+churn+" baseline="+row.linear.wall_median_ms+
    "ms index="+row.indexed.wall_median_ms+"ms");
  }
  assert.equal(sha(compiler),prior.compiler,"active compiler changed during A/B");
  assert.equal(sha(gcSource),prior.gc,"active GC changed during A/B");
  assert.equal(sha(indexSource),prior.index,"active index source changed during A/B");
  assert.equal(sha(frozen),prior.gp36,"frozen GP36 changed");
  assert.equal(sha(release),prior.zip,"frozen GP36 ZIP changed");
  const receipt={status:"PASS",schema:"N3TIR57-native-gc-temp-index-AB-v1",
   comparison:"two isolated compiler builds; only GC index minimum threshold changed",
   forced_fallback_threshold:4294967295,real_threshold:4096,
   max_indexed_objects:262144,temporary_table:"power of two slots >=2*n (up to 4 MiB)",
   extra_memory_not_charged_to_memory_used:true,
   same_stdout_all_runs:true,rows,
   method:"3 measured process wall-clock samples after one warmup; includes Windows launch",
   disclaimer:"Not isolated GC CPU time or proof of optimal scalability",
   original_compiler_sha256:prior.compiler,
   baseline_compiler_sha256:old.sha256,indexed_compiler_sha256:updated.sha256,
   baseline_index_source_sha256:old.index_sha256,
   indexed_source_sha256:updated.index_sha256,
   GC_source_sha256:prior.gc,frozen_gp36_sha256:prior.gp36,
   frozen_zip_sha256:prior.zip,
   test_sha256:sha(__filename),NOD3_1_0:"HOLD"};
  fs.writeFileSync(path.join(outDir,"MACRO_A_NATIVE_GC_INDEX_AB_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR57 controlled indexed/linear AB Windows PE64 and GP36 frozen");
 }finally{
  fs.rmSync(temp,{recursive:true,force:true,maxRetries:8,retryDelay:150});
 }
});
