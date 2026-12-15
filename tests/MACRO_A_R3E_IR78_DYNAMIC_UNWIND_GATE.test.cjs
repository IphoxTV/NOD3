"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=14000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1500000});
function pe(file){
 const b=fs.readFileSync(file),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,sec=op+b.readUInt16LE(coff+16);
 const sections=Array.from({length:b.readUInt16LE(coff+2)},(_,i)=>{const p=sec+i*40;return {name:b.toString("ascii",p,p+8).replace(/\0.*$/,""),rva:b.readUInt32LE(p+12),length:b.readUInt32LE(p+8),raw:b.readUInt32LE(p+16),off:b.readUInt32LE(p+20)};});
 return {b,sections,exceptionBytes:b.readUInt32LE(op+116+3*8),imageSize:b.readUInt32LE(op+56)};
}
test("N3TIR78 dynamic unwind PE sections >512 bytes each with 54 native records, actual Win64 lookup after rebase",()=>{
 assert.ok(vc);
 const immutable={gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3e_ir78_dynamic");fs.mkdirSync(dir,{recursive:true});
 try{
  const batch=path.join(dir,"boot.cmd"),probe=path.join(dir,"probe.exe"),c=path.join(root,"tests","fixtures","ir78_dynamic_loader_probe.c");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"if errorlevel 1 exit /b 43",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",batch],root,33000);
  assert.equal(r.status,0,"compiler/harness build "+r.stdout+"\n"+r.stderr);
  const ccsha=sha(compiler),corpus=path.join(dir,"src");fs.mkdirSync(corpus,{recursive:true});
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(corpus,"graphs"),{recursive:true});
  const helpers=Array.from({length:30},(_,i)=>"fn helper"+i+"()->int { return "+(i===29?0:i)+"; }").join("\n");
  const program='graph "graphs/parabola.n3" as parabola;\n'+helpers+"\n"+
   'fn main()->int { let argv:list=args(); let g:map=parabola(2); let target:map=parabola_seek(0);'+
   'let keep:list=list("alive"); var i:int=0; while(i<40){ let scratch:list=list("temp"+"data"); i=i+1;}'+
   'let reclaimed:num=gc(); assert(reclaimed>=0); assert(get(g,"y")==16);'+
   'assert(get(target,"y")==25); assert(keep[0]=="alive"); print(str(0.1+0.2));'+
   'return len(argv)+helper29(); }\n';
  const source=path.join(corpus,"main.n3");fs.writeFileSync(source,program);
  const old=path.join(dir,"general.exe"),oldC=path.join(dir,"general.c"),next=path.join(dir,"new.exe");
  r=run(compiler,["--general-ir",source,oldC],dir,16000);
  assert.equal(r.status,0,"General C11 IR generation "+r.stdout+"\n"+r.stderr);
  r=run(compiler,["--ir76-native-aslr-unwind",source,next],dir,16000);
  assert.equal(r.status,0,"IR78 native compilation "+r.stdout+"\n"+r.stderr);
  const compileC11=path.join(dir,"build_general.cmd");
  fs.writeFileSync(compileC11,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /Od /std:c11 /W4 /WX /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+
    path.join(root,"include")+'" /Fe:"'+old+'" "'+oldC+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",compileC11],dir,27000);
  assert.equal(r.status,0,"C11 build "+r.stdout+"\n"+r.stderr);
  for(const [i,args]of [[],["a"],["a","two words"],["","quoted","yes"]].entries()){
   const x=run(old,args,dir),y=run(next,args,dir);
   assert.equal(x.status,args.length,"IR43 runtime case "+i+" "+x.stderr);
   assert.equal(y.status,x.status,"IR78 runtime case "+i+" "+y.stdout+"\n"+y.stderr);
   assert.equal(y.stdout.replace(/\r\n/g,"\n"),"0.3\n");
   assert.equal(y.stdout.replace(/\r\n/g,"\n"),x.stdout.replace(/\r\n/g,"\n"),"normalized IR78 vs C11 stdout");
  }
  const img=pe(next);
  assert.deepEqual(img.sections.map(x=>x.name),[".text",".data",".reloc",".pdata",".xdata"]);
  const pd=img.sections[3],xd=img.sections[4];
  assert.equal(img.exceptionBytes,54*12,"expected 31 functions + 2 graph + GC + args + 19 formatter");
  assert.equal(pd.length,648);assert.equal(pd.raw,1024,"pdata must cross 512-byte boundary");
  assert.equal(xd.length,1048);assert.equal(xd.raw,1536,"xdata must cross 1024-byte boundary");
  assert.equal(xd.off,pd.off+pd.raw,"xdata file offset follows variable pdata raw length");
  assert.ok(xd.rva>=pd.rva+pd.length,"xdata RVA follows pdata RVA without overlap");
  assert.ok(img.imageSize>=xd.rva+xd.length);
  r=run(probe,[next,"54"],dir,14000);
  assert.equal(r.status,0,"Windows loader/unwind lookup "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/IR78 dynamic Windows lookup PASS count=54 chained=[1-9]\d* rebased=1/);
  /* Frontend's 32-function maximum: 31 helpers + main. This grows
   * metadata to 55 RUNTIME_FUNCTION entries without changing source
   * semantics or affecting the historical 16-function IR43 limit.
   */
  const maxSource=path.join(corpus,"max32.n3"),maxExe=path.join(dir,"max32.exe");
  fs.writeFileSync(maxSource,program.replace("fn main()->int {",
    "fn helper30()->int { return 0; }\nfn main()->int {"));
  r=run(compiler,["--ir76-native-aslr-unwind",maxSource,maxExe],dir,16000);
  assert.equal(r.status,0,"frontend 32-function native boundary "+r.stdout+"\n"+r.stderr);
  const maxResult=run(maxExe,["valid"],dir,12000);
  assert.equal(maxResult.status,1,"32-function runtime "+maxResult.stdout+"\n"+maxResult.stderr);
  assert.equal(maxResult.stdout.replace(/\r\n/g,"\n"),"0.3\n");
  const maxPE=pe(maxExe);
  assert.equal(maxPE.exceptionBytes,55*12,"32-function frontend maximum + all helper records");
  assert.equal(maxPE.sections[3].raw,1024);assert.equal(maxPE.sections[4].raw,1536);
  r=run(probe,[maxExe,"55"],dir,14000);
  assert.equal(r.status,0,"Windows lookup at 32-function boundary "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/IR78 dynamic Windows lookup PASS count=55 chained=[1-9]\d* rebased=1/);
  assert.equal(sha(compiler),ccsha);assert.equal(sha(gp),immutable.gp);assert.equal(sha(zip),immutable.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3E-IR78-dynamic-unwind-sections-v1",
   native_functions:31,graph_thunks:2,gc_helpers:1,args_helpers:1,formatter_coff_records:19,
   runtime_function_records:54,pdata:{size:pd.length,raw:pd.raw,rva:pd.rva},
   xdata:{size:xd.length,raw:xd.raw,rva:xd.rva},runtime_cases:4,
   real_Windows_ASLR_rebased:true,real_Windows_unwind_lookups:54,
   frontend_max_32_function_variant_verified:true,unwind_entries_at_max:55,
   full_exception_unwind_all_sites_certified:false,
   compiler_sha256:ccsha,gp36_sha256:immutable.gp,gp36_zip_sha256:immutable.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3E_IR78_DYNAMIC_UNWIND_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] IR78 .pdata/.xdata dynamic: 54/54 and 55/55 Win64 lookup after rebase, C11 runtime parity, frontend32");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:170});}
});