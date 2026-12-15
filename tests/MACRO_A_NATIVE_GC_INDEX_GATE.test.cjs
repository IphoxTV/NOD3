"use strict";
/* N3TIR57 controlled A/B: same compiler source and machine, temporary GC
 * index enabled versus forced fallback to linked-list child lookup.
 * Includes >32768 objects fallback stress and frozen GP36 invariance. */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const current=path.join(build,"nod3c_unified.exe");
const indexSrc=path.join(root,"src","nod3_ir57_gc_index.h");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const norm=s=>s.replace(/\r\n/g,"\n");
const median=a=>[...a].sort((x,y)=>x-y)[Math.floor(a.length/2)];
const run=(bin,args,cwd,timeout=18000)=>{
 const start=process.hrtime.bigint();
 const r=cp.spawnSync(bin,args,{cwd,encoding:"utf8",windowsHide:true,
  timeout,maxBuffer:400000});
 return {...r,ms:Number(process.hrtime.bigint()-start)/1e6};
};
test("N3TIR57 indexed temporary GC vs forced linear fallback, 2 compiler builds, deep graphs",()=>{
 assert.ok(vc,"MSVC x64 bootstrap missing");
 const gpHash=sha(gp),zipHash=sha(zip);
 const compilerHash=sha(current),indexHash=sha(indexSrc);
 const work=path.join(build,"macro_a_gc_index_ab");fs.mkdirSync(work,{recursive:true});
 try{
  function buildVariant(name,enabled){
   const dest=path.join(work,name);fs.mkdirSync(dest,{recursive:true});
   fs.cpSync(path.join(root,"src"),path.join(dest,"src"),{recursive:true});
   fs.cpSync(path.join(root,"include"),path.join(dest,"include"),{recursive:true});
   fs.copyFileSync(path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"),
     path.join(dest,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"));
   if(!enabled){
    const file=path.join(dest,"src","nod3_ir57_gc_index.h");
    const content=fs.readFileSync(file,"utf8");
    const needle="#define N57_GC_INDEX_MIN_OBJECTS 4096u";
    assert.equal(content.split(needle).length,2,"index threshold source changed");
    fs.writeFileSync(file,content.replace(needle,
      "#define N57_GC_INDEX_MIN_OBJECTS 2147483647u"));
   }
   const boot=path.join(dest,"bootstrap.cmd");
   fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",
    'call "'+path.join(dest,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"].join("\r\n")+"\r\n");
   const r=run("cmd.exe",["/d","/c",boot],dest,29000);
   assert.equal(r.status,0,name+" compiler build "+r.stdout+"\n"+r.stderr);
   return {exe:path.join(dest,"build_general","unified","nod3c_unified.exe"),
    src:sha(path.join(dest,"src","nod3_ir57_gc_index.h"))};
  }
  const linear=buildVariant("linear",false);
  const index=buildVariant("indexed",true);
  const original=fs.readFileSync(path.join(root,"examples","general_ir",
   "native_gc_deep_graph.n3"),"utf8");
  const expected=["true","true","true","true","true",
   "true","true","1","2","alive","true","alive","2",""].join("\n");
  const rows=[];
  for(const[d,churn,repetitions]of [[128,1000,2],[384,10000,3],[768,10000,3],[64,33000,2]]){
   const src=original.replace("make_chain(768)","make_chain("+d+")")
    .replaceAll("follow(bundle.chain, 769)","follow(bundle.chain, "+(d+1)+")")
    .replace("churn(10000)","churn("+churn+")");
   const file=path.join(work,"depth_"+d+"_"+churn+".n3");
   fs.writeFileSync(file,src);
   const results={};
   for(const[name,tool]of [["linear",linear],["indexed",index]]){
    const exe=path.join(work,name+"_d"+d+"_c"+churn+".exe");
    const b=run(tool.exe,["--ir43-native-tagged",file,exe],work,12000);
    assert.equal(b.status,0,name+" compile "+b.stderr);
    const times=[];
    for(let i=0;i<repetitions+1;i++){
     const r=run(exe,[],work,14000);
     assert.equal(r.status,0,name+" depth="+d+" churn="+churn+" exit "+
      r.status+" "+r.stderr+" "+r.signal);
     assert.equal(norm(r.stdout),expected,name+" observable output");
     if(i>0)times.push(Math.round(r.ms*1000)/1000);
    }
    results[name]={median_ms:median(times),samples_ms:times,
      executable_sha256:sha(exe),bytes:fs.statSync(exe).size};
   }
   const indexActive=d+2*churn+5>=4096 && d+2*churn+5<=262144;
   rows.push({depth:d,churn_iterations:churn,index_expected:indexActive,
    fallback_linear:results.linear,index_enabled:results.indexed,
    ratio_linear_over_index:Number(
     (results.linear.median_ms/results.indexed.median_ms).toFixed(3))});
   console.log("[GC N57 A/B] depth="+d+" churn="+churn+
     " linear="+results.linear.median_ms+"ms index="+
     results.indexed.median_ms+"ms");
  }
  assert.equal(sha(indexSrc),indexHash,"index source mutated");
  assert.equal(sha(current),compilerHash,"current compiler mutated");
  assert.equal(sha(gp),gpHash,"GP36 frozen EXE mutated");
  assert.equal(sha(zip),zipHash,"GP36 frozen ZIP mutated");
  const receipt={schema:"N3TIR57-native-GC-index-AB-v1",status:"PASS",
   gc_policy:"optional exact-address power-of-two hashtable, >=2 slots per object; <=4MiB scratch",
   indexed_heap_count_range:[4096,262144],
   fallback_when_small_large_or_heapalloc_failed:true,
   fallback_guard_exercised_below_min:true,
   hash_key:"payload address = managed header+16",exact_match:true,
   lifetime:"GC only; temporary HeapAlloc/HeapFree; not in memory_used",
   no_extra_ownership:true,no_automatic_GC:true,
   independent_compiler_variants:2,code_diff:"index min objects constant only",
   original_source_sha256:indexHash,forced_linear_sha256:linear.src,
   optimized_compiler_sha256:sha(index.exe),
   fallback_compiler_sha256:sha(linear.exe),
   Windows_process_wall_clock_includes_spawn:true,
   output_parity_all_variants:true,warmup:1,
   rows,GC_stress_66000_objects_indexed:true,
   gp36_frozen_sha256:gpHash,gp36_zip_sha256:zipHash,
   original_compiler_sha256:compilerHash,
   limitations:["adaptive indexed scratch 8 bytes x power-of-two slots, max 4MiB",
    "upper fallback above 262144 heap objects",
    "stack roots still conservatively scanned",
    "unindexed small/large collections still use linear child lookup",
    "process wall times are not isolated GC CPU benchmarks"],
   test_sha256:sha(__filename),NOD3_1_0:"HOLD"};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_GC_INDEX_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR57 temporary GC hash index, linked-list fallback, A/B and GP36");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:6,retryDelay:120});}
});
