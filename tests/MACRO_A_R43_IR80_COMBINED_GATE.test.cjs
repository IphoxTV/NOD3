"use strict";
/* IR80 remains opt-in. Combined safepoint, ASLR and unwind verification.
 * Never promote to 1.0 merely because sampled exception sites pass. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),
 path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const {inspect}=require("./helpers/pe64_validator.cjs");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(root,"build_general","r42_cmake_build","Release","nod3c_unified_r42.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=16000)=>cp.spawnSync(exe,args,{cwd,windowsHide:true,encoding:"utf8",timeout:t,maxBuffer:1000000});
const mode="--ir80-native-unicode-files";
const norm=s=>s.replace(/\r\n/g,"\n");
test("R4.3 IR80 experimental combined auto-GC + ASLR + unwind, Windows real exception probes and C11 parity contract",()=>{
 assert.ok(vc,"MSVC probe compilation unavailable");
 const immutable={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r43_ir80");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const corpus=[
   {name:"recursive",src:path.join(root,"examples","general_ir","native_auto_gc_recursive_roots.n3"),
    expected:"prealive\ntrue\nalive\ntrue\n"},
   {name:"boolean_join",src:path.join(root,"examples","general_ir","native_auto_gc_boolean_join.n3"),
    expected:"abYES\nalive\nok\ntrue\n"},
   {name:"graph",src:path.join(root,"examples","general","native_graph_auto_gc_stress.n3"),
    expected:"roots 16 25 true true\nafter 25 true\ntrue\n"}
  ];
  const compiled=[];
  for(const testCase of corpus){
   const exe=path.join(dir,testCase.name+".exe"),c=run(cc,[mode,testCase.src,exe],dir);
   assert.equal(c.status,0,testCase.name+" combined compile "+c.stdout+" "+c.stderr);
   assert.match(c.stderr,/CFG-verified reachable=\d+/);
   const img=inspect(exe);
   assert.equal(img.aslr,true,testCase.name+" must be ASLR enabled");
   assert.ok(img.frames>=2,"missing auto-GC function metadata");
   const x=run(exe,[],dir,18000);
   assert.equal(x.status,0,testCase.name+" combined runtime "+x.stdout+" "+x.stderr);
   assert.equal(norm(x.stdout),testCase.expected,testCase.name+" output");
   compiled.push({name:testCase.name,frames:img.frames,compiler_output:c.stderr.trim().slice(0,220),source_sha256:sha(testCase.src)});
  }
  const srcDir=path.join(dir,"src");fs.mkdirSync(srcDir,{recursive:true});
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(srcDir,"graphs"),{recursive:true});
  const source=path.join(srcDir,"all_helpers.n3"),allExe=path.join(dir,"all_helpers.exe");
  const original=fs.readFileSync(path.join(root,"examples","general_ir","ir77_all_helpers.n3"),"utf8");
  const expanded=original.replace("fn main() -> int {",
    "fn helper0()->int {return 0;}\nfn helper1()->int {return 1;}\nfn main() -> int {")
    .replace("i < 40","i < 88000");
  assert.notEqual(expanded,original);
  fs.writeFileSync(source,expanded);
  const buildNative=run(cc,[mode,source,allExe],dir,16000);
  assert.equal(buildNative.status,0,"combined all-helpers compile "+buildNative.stdout+" "+buildNative.stderr);
  assert.match(buildNative.stderr,/CFG-verified reachable=/);
  for(const args of [[],["alpha"],["alpha","two words"]]){
   const result=run(allExe,args,dir,18000);
   assert.equal(result.status,args.length,"combined runtime args "+result.stdout+" "+result.stderr);
   assert.equal(norm(result.stdout),"0.3\n");
  }
  const img=inspect(allExe);
  assert.equal(img.aslr,true);
  assert.equal(img.frames,26,"three General + two graph + GC + args + nineteen COFF records");
  assert.ok(img.chained>0);
  const invalid=path.join(dir,"over_capacity.n3"),sentinel=path.join(dir,"preserve.exe");
  fs.writeFileSync(invalid,Array.from({length:33},(_,i)=>"fn extra"+i+"()->int {return 1;}").join("\n")+
    "\nfn main()->int {return 0;}\n");
  const sentinelBytes=Buffer.from("NOD3_IR80_PRESERVE_PREEXISTING_EXE");
  fs.writeFileSync(sentinel,sentinelBytes);
  const rejected=run(cc,[mode,invalid,sentinel],dir);
  assert.notEqual(rejected.status,0,"out-of-capacity IR80 unexpectedly accepted");
  assert.deepEqual(fs.readFileSync(sentinel),sentinelBytes,"IR80 rejection modified existing EXE");
  const shortSrc=path.join(srcDir,"short_oracle.n3");
  fs.writeFileSync(shortSrc,expanded.replace("i < 88000","i < 40"));
  const shortExe=path.join(dir,"short_ir80.exe"),oracleC=path.join(dir,"oracle.c"),oracleExe=path.join(dir,"oracle.exe");
  const shortNative=run(cc,[mode,shortSrc,shortExe],dir);
  assert.equal(shortNative.status,0,"IR80 short oracle sample "+shortNative.stderr);
  const emitC=run(cc,["--general-ir",shortSrc,oracleC],dir);
  assert.equal(emitC.status,0,"General C11 oracle emit "+emitC.stderr);
  const b=path.join(dir,"probes.cmd"),names=[
   ["loader","ir78_dynamic_loader_probe.c"],
   ["gc","ir76_gc_real_exception_probe.c"],
   ["graph","ir76_graph_rebased_real_exception_probe.c"],
   ["decimal","ir79_formatter_real_exception_probe.c"]
  ];
  const lines=["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42"];
  for(const [n,file] of names){
   lines.push('cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+path.join(dir,n+".exe")+
    '" "'+path.join(root,"tests","fixtures",file)+'" /link /Brepro');
   lines.push("if errorlevel 1 exit /b 43");
  }
  lines.push('cl /nologo /Od /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
   path.join(root,"include")+'" /Fe:"'+oracleExe+'" "'+oracleC+'" /link /Brepro');
  lines.push("if errorlevel 1 exit /b 44");
  lines.push("exit /b 0");
  fs.writeFileSync(b,lines.join("\r\n")+"\r\n");
  const built=run("cmd.exe",["/d","/c",b],dir,28000);
  assert.equal(built.status,0,"Win64 probes compilation "+built.stdout+" "+built.stderr);
  for(const args of [[],["alpha"],["alpha","two words"]]){
   const native=run(shortExe,args,dir),oracle=run(oracleExe,args,dir);
   assert.equal(native.status,oracle.status,"IR80 vs C11 exit");
   assert.equal(norm(native.stdout),norm(oracle.stdout),"IR80 vs C11 stdout");
  }
  const probes=[
   ["loader",[allExe,String(img.frames)],/IR78 dynamic Windows lookup PASS count=26 chained=\d+ rebased=1/],
   ["gc",[allExe],/GC real Win64 unwind PASS 2\/2/],
   ["graph",[allExe,"--deep","--require-rebased"],/graph-real-unwind PASS thunks=2 mode=live-RPN-operand/],
   ["decimal",[allExe],/IR77 formatter real Windows unwind PASS 4\/4 incl chained record/]
  ];
  const executed=[];
  for(const [name,args,pattern] of probes){
   const r=run(path.join(dir,name+".exe"),args,dir,18000);
   assert.equal(r.status,0,name+" Win64 probe "+r.stdout+" "+r.stderr);
   assert.match(r.stdout,pattern,name+" missing expected probe evidence");
   executed.push({name,status:r.status,stdout:r.stdout.slice(0,900)});
  }
  assert.equal(sha(cc),immutable.cc);assert.equal(sha(gp),immutable.gp);assert.equal(sha(zip),immutable.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-IR80-Unicode-GC-ASLR-unwind-v1",mode,
   all_helpers_runtime_cases:3,small_general_C11_parity_cases:3,
   heavy_churn_allocations:88000,recursive_depth:24,
   scenario_results:compiled,all_helpers_unwind_entries:img.frames,chained:img.chained,
   Windows_rebased_loader_all_entries:true,real_gc_INT3_sites:2,real_graph_INT3_sites:2,
   formatter_probe_pass:true,probes:executed,
   invalid_source_rejected_without_overwriting_existing_exe:true,
   auto_gc_DEFAULT_QUALIFIED:false,all_exception_sites_qualified:false,full_SEH_qualified:false,
   compiler_sha256:immutable.cc,gp36_sha256:immutable.gp,gp36_zip_sha256:immutable.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R43_IR80_COMBINED_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.3] IR80 auto-GC+ASLR+unwind all helpers 26/26 + real Win64 GC/graph/formatter probes; GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});