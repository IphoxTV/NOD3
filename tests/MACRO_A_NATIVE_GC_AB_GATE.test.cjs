"use strict";
/* N3TIR56 controlled A/B: isolated source copies, two compiler builds,
 * identical test programs, same host, and frozen GP36 unchanged. */
const{test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const gc=path.join(root,"src","nod3_ir45_gc.h");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const compiler=path.join(build,"nod3c_unified.exe");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
 "C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(bin,args,cwd,timeout=18000)=>{
 const start=process.hrtime.bigint();
 const r=cp.spawnSync(bin,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:500000});
 return {...r,ms:Number(process.hrtime.bigint()-start)/1e6};
};
const median=a=>[...a].sort((x,y)=>x-y)[Math.floor(a.length/2)];
const norm=s=>s.replace(/\r\n/g,"\n");
function oldGC(code){
 const snippets=[
  [" n45_bt_mem(c,12,59,4);\n size_t already_scanned=jcc(c,0x82); /* jc: do not visit twice */\n n45_bt_mem(c,12,59,5); /* mark as scanned for this GC cycle */\n",""],
  [" rel(c,already_scanned,c->n);\n",""],
  [" n45_bt_mem(c,12,59,6); /* clear scanned so next GC can revisit */\n",""]
 ];
 for(const[a,b]of snippets){
  assert.equal(code.split(a).length,2,"expected exact old collector patch");
  code=code.replace(a,b);
 }
 return code;
}
test("N3TIR56 A/B isolated old/current GC emitters, identical graph results and measured process wall time",()=>{
 assert.ok(vc,"MSVC x64 tools required");
 const frozen=sha(gp),archive=sha(zip),sourceGC=sha(gc);
 const sourceCompiler=sha(compiler);
 fs.mkdirSync(build,{recursive:true});
 const temp=path.join(build,"macro_a_gc_ab");fs.mkdirSync(temp,{recursive:true});
 try{
  function isolatedBuild(name){
   const dir=path.join(temp,name);fs.mkdirSync(dir,{recursive:true});
   fs.cpSync(path.join(root,"src"),path.join(dir,"src"),{recursive:true});
   fs.cpSync(path.join(root,"include"),path.join(dir,"include"),{recursive:true});
   fs.copyFileSync(path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"),
    path.join(dir,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat"));
   /* Disable the later N3TIR57 index in BOTH isolated variants so this
    * remains a clean A/B of the N3TIR56 visited-once bit only. */
   const idx=path.join(dir,"src","nod3_ir57_gc_index.h");
   const idxCode=fs.readFileSync(idx,"utf8");
   const minRule="#define N57_GC_INDEX_MIN_OBJECTS 4096u";
   assert.equal(idxCode.split(minRule).length,2,"index threshold source changed");
   fs.writeFileSync(idx,idxCode.replace(minRule,
     "#define N57_GC_INDEX_MIN_OBJECTS 2147483647u"));
   if(name==="legacy"){
    const f=path.join(dir,"src","nod3_ir45_gc.h");
    fs.writeFileSync(f,oldGC(fs.readFileSync(f,"utf8")));
   }
   const batch=path.join(dir,"bootstrap.cmd");
   fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',
    "if errorlevel 1 exit /b 41",'call "'+
    path.join(dir,"tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',
    "exit /b %errorlevel%"].join("\r\n")+"\r\n");
   const r=run("cmd.exe",["/d","/c",batch],dir,29000);
   assert.equal(r.status,0,name+" compiler build "+r.stdout+"\n"+r.stderr);
   return {exe:path.join(dir,"build_general","unified","nod3c_unified.exe"),
    gc:sha(path.join(dir,"src","nod3_ir45_gc.h"))};
  }
  const old=isolatedBuild("legacy"),updated=isolatedBuild("scan_once");
  const program=fs.readFileSync(path.join(root,"examples","general_ir","native_gc_deep_graph.n3"),"utf8");
  const expected=["true","true","true","true","true","true","true",
   "1","2","alive","true","alive","2",""].join("\n");
  const rows=[];
  for(const depth of [128,256,384]){
   const src=program.replace("make_chain(768)","make_chain("+depth+")")
    .replaceAll("follow(bundle.chain, 769)","follow(bundle.chain, "+(depth+1)+")")
    .replace("churn(10000)","churn(250)");
   const input=path.join(temp,"chain_"+depth+".n3");fs.writeFileSync(input,src);
   const results={};
   for(const[name,build]of [["legacy",old],["scan_once",updated]]){
    const exe=path.join(temp,name+"_"+depth+".exe");
    const cc=run(build.exe,["--ir43-native-tagged",input,exe],temp,14000);
    assert.equal(cc.status,0,name+" compiler "+cc.stderr);
    const times=[];
    for(let i=0;i<4;i++){
     const r=run(exe,[],temp,12000);
     assert.equal(r.status,0,name+" depth "+depth+" "+r.stderr+" "+r.signal);
     assert.equal(norm(r.stdout),expected,name+" output mismatch");
     if(i>0)times.push(Math.round(r.ms*1000)/1000);
    }
    results[name]={median_ms:median(times),samples_ms:times,
     binary_sha256:sha(exe),binary_bytes:fs.statSync(exe).size};
   }
   rows.push({depth,transient_iterations:250,
    legacy:results.legacy,scan_once:results.scan_once,
    ratio_old_to_new:Number((results.legacy.median_ms/results.scan_once.median_ms).toFixed(3))});
   console.log("[A/B] depth "+depth+" old="+results.legacy.median_ms+
    "ms new="+results.scan_once.median_ms+"ms");
  }
  assert.equal(sha(gc),sourceGC,"current GC source changed");
  assert.equal(sha(compiler),sourceCompiler,"active compiler changed");
  assert.equal(sha(gp),frozen,"GP36 compiler changed");
  assert.equal(sha(zip),archive,"GP36 archive changed");
  const receipt={status:"PASS",schema:"N3TIR56-controlled-GC-AB-v1",
   comparison:"two isolated compilers, N3TIR57 lookup index disabled in BOTH, bit59 scanned-once only difference",
   index_disabled_in_both_compilers:true,
   original_gc_sha256:sourceGC,legacy_gc_sha256:old.gc,
   scan_once_gc_sha256:updated.gc,compiler_original_sha256:sourceCompiler,
   legacy_compiler_sha256:sha(old.exe),
   optimized_compiler_sha256:sha(updated.exe),
   process_wall_includes_Windows_spawn:true,repetitions:3,warmup:1,
   exact_stdout_parity_all_graphs:true,rows,
   limitations:"CPU GC time not isolated; forced fallback child lookup O(heap nodes)",
   frozen_gp36_sha256:frozen,archive_sha256:archive,
   test_sha256:sha(__filename)};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_GC_AB_GATE.json"),
   JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] isolated two compiler GC A/B, no original code mutation");
 }finally{fs.rmSync(temp,{recursive:true,force:true,maxRetries:8,retryDelay:140});}
});
