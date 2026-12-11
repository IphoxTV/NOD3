"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),
 cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function source(){
 let s='graph "graphs/parabola.n3" as parabola;\n';
 for(let i=0;i<31;i++){
  const n=[1,5,12,23][i%4];
  s+="fn h"+i+"()->int { "+Array.from({length:n},(_,j)=>"let x"+j+":int="+j+";").join(" ")+" return x"+(n-1)+"; }\n";
 }
 s+='fn main()->int { let argv:list=args(); let g:map=parabola(2); let target:map=parabola_seek(0); let keep:list=list("alive");'+
 ' var i:int=0; while(i<1200) { let scratch:list=list("temporary"); i=i+1; }'+
 ' let reclaimed:num=gc(); assert(reclaimed>=0); assert(g["y"]==16); assert(target["y"]==25);'+
 ' assert(keep[0]=="alive"); print(str(0.1+0.2)); return len(argv)+h0(); }\n';
 return s;
}
test("R3.F2 32 separate General frames, 4 prologue sizes and 3 stack depths each reconstruct exact caller",()=>{
 assert.ok(vc,"MSVC probe toolchain unavailable");
 const hash={cc:sha(compiler),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3f2_general_frames");
 fs.mkdirSync(work,{recursive:true});
 try{
  const srcdir=path.join(work,"src");fs.mkdirSync(srcdir,{recursive:true});
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(srcdir,"graphs"),{recursive:true});
  const file=path.join(srcdir,"main.n3"),exe=path.join(work,"combined.exe");
  fs.writeFileSync(file,source());
  const c=run(compiler,["--ir79-native-auto-gc-aslr-unwind",file,exe],work);
  assert.equal(c.status,0,"IR79 32 functions emit "+c.stdout+"\n"+c.stderr);
  for(const args of [[],["x"]]){
   const r=run(exe,args,work);
   assert.equal(r.status,args.length,"runtime output "+r.stdout+"\n"+r.stderr);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"0.3\n");
  }
  const probe=path.join(work,"probe.exe"),buildCmd=path.join(work,"build_probe.cmd");
  fs.writeFileSync(buildCmd,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+
   path.join(root,"tests","fixtures","ir80_general_body_unwind_probe.c")+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const compiled=run("cmd.exe",["/d","/c",buildCmd],work,29000);
  assert.equal(compiled.status,0,"MSVC harness "+compiled.stdout+"\n"+compiled.stderr);
  const verified=run(probe,[exe,"32"],work);
  assert.equal(verified.status,0,"real RtlVirtualUnwind "+verified.stdout+"\n"+verified.stderr);
  assert.match(verified.stdout,/functions=32 variants=96 classes=64,96,144,240/);
  assert.equal(sha(compiler),hash.cc);assert.equal(sha(gp),hash.gp);assert.equal(sha(zip),hash.zip);
  const receipt={schema:"NOD3-R3F2-general-frame-matrix-v1",status:"PASS_RESTRICTED",
   mode:"--ir79-native-auto-gc-aslr-unwind",general_functions:32,frame_sizes:[64,96,144,240],
   simulated_live_stack_depths_bytes:[0,64,192],verified_general_unwind_cases:96,
   RtlLookupFunctionEntry:true,RtlVirtualUnwind:true,real_exception_in_each_function:false,
   verified_prologue_and_epilogue_fault_sites:false,source_sha256:sha(file),
   compiler_sha256:hash.cc,gp36_sha256:hash.gp,gp36_zip_sha256:hash.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3F2_GENERAL_FRAME_MATRIX_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R3.F2] 32 General frames x3 synthetic stack depths = 96 Windows RtlVirtualUnwind checks");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});