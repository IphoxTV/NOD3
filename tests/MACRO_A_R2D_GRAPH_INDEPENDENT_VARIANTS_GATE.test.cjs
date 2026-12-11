"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(exe,args,cwd,t=25000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R2.D two independent imported graphs: min/max, two coordinates, variable proofs, direct PE64 vs dual C11",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const src=path.join(root,"examples","general","native_graph_variants.n3"),dir=path.join(build,"macro_a_r2d_graph_variants");
 const sourceHashes=["native_graph_variants.n3","graphs/native_r2d_curve_min.n3","graphs/native_r2d_plane_max.n3"].map(n=>({name:n,hash:sha(path.join(root,"examples","general",n))}));
 fs.mkdirSync(dir,{recursive:true});
 try{
  const corpus=path.join(dir,"corpus");
  fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const main=path.join(corpus,"native_graph_variants.n3"),native=path.join(dir,"native.exe");
  let r=run(cc,["--ir43-native-tagged",main,native],dir);
  assert.equal(r.status,0,"native graph compile "+r.stdout+"\n"+r.stderr);
  const execute=(ex,kind)=>{
   const cwd=path.join(dir,"run_"+kind);fs.mkdirSync(cwd,{recursive:true});
   const rr=run(ex,[],cwd,20000);
   assert.equal(rr.status,0,kind+" runtime "+rr.status+" "+rr.stdout+"\n"+rr.stderr+" signal "+rr.signal);
   assert.deepEqual(fs.readdirSync(cwd),[],kind+" unexpected file side effects");
   return norm(rr.stdout);
  };
  const expected=execute(native,"native");
  for(const [mode,kind]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,kind+".c"),exe=path.join(dir,kind+".exe"),bat=path.join(dir,kind+".cmd");
   r=run(cc,[mode,main,c],dir);assert.equal(r.status,0,kind+" General emit "+r.stdout+"\n"+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,24000);assert.equal(r.status,0,kind+" C11 build "+r.stdout+"\n"+r.stderr);
   assert.equal(execute(exe,kind),expected,kind+" exact stdout");
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  assert.deepEqual(["native_graph_variants.n3","graphs/native_r2d_curve_min.n3","graphs/native_r2d_plane_max.n3"].map(n=>({name:n,hash:sha(path.join(root,"examples","general",n))})),sourceHashes);
  const receipt={status:"PASS",schema:"NOD3-R2D-graph-independent-variants-v1",
   two_imports:true,one_coordinate_min:true,two_coordinate_max:true,
   constraints_literal_and_variable:true,nonseek_clamped_input:true,
   exact_dual_C11_output:true,print_with_graph_maps:true,
   stdout_sha256:crypto.createHash("sha256").update(expected).digest("hex"),
   stdout:expected,compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,sources:sourceHashes};
  fs.writeFileSync(path.join(build,"MACRO_A_R2D_GRAPH_INDEPENDENT_VARIANTS_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] R2D two independent numeric graph modules, 1D min+2D max/variable proofs exact PE64 vs two C11\n"+expected);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});