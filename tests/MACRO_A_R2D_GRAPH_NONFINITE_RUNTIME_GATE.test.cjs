"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex"),norm=s=>s.replace(/\r\n/g,"\n");
const run=(ex,args,cwd,t=22000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R2D graph non-finite intermediate is rejected at runtime with same exit+stdout as both General C11",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r2d_nonfinite_node");fs.mkdirSync(dir,{recursive:true});
 try{
  const graph=path.join(dir,"graph.n3"),source=path.join(dir,"main.n3"),native=path.join(dir,"native.exe");
  fs.writeFileSync(graph,'app "nonfinite"\nin! a : num[-10..10] = 0\nin! b : num[-2..2] = 0\nv! unsafe = a /? b\nv! after = unsafe ?: 17\n');
  fs.writeFileSync(source,'graph "graph.n3" as g;\nfn main()->int { print("start"); let result: map = g(4,0); print("UNREACHABLE",result["after"]); return 0; }\n');
  let r=run(cc,["--ir43-native-tagged",source,native],dir);
  assert.equal(r.status,0,"native compile "+r.stdout+"\n"+r.stderr);
  const check=(exe,id)=>{
   const cwd=path.join(dir,"run_"+id);fs.mkdirSync(cwd,{recursive:true});
   const rr=run(exe,[],cwd,14000);
   assert.equal(rr.status,2,id+" should reject exposed nonfinite graph node "+rr.stdout+"\n"+rr.stderr);
   assert.equal(norm(rr.stdout),"start\n",id+" emitted after failed graph");
   assert.deepEqual(fs.readdirSync(cwd),[],id+" file side effects");
   return norm(rr.stderr);
  };
  const nativeError=check(native,"native");
  for(const [mode,id]of [["--general-ir","ir"],["--general-legacy","legacy"]]){
   const c=path.join(dir,id+".c"),exe=path.join(dir,id+".exe"),bat=path.join(dir,id+".cmd");
   r=run(cc,[mode,source,c],dir);assert.equal(r.status,0,id+" C11 emit "+r.stderr);
   const cl='cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro';
   fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",cl,"exit /b %errorlevel%"].join("\r\n")+"\r\n");
   r=run("cmd.exe",["/d","/c",bat],root,23000);assert.equal(r.status,0,id+" C11 build "+r.stdout+"\n"+r.stderr);
   const err=check(exe,id);
   assert.match(err,/non-finite numeric result/,id+" expected C11 numeric error");
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R2D_GRAPH_NONFINITE_RUNTIME_GATE.json"),JSON.stringify({
   status:"PASS",schema:"NOD3-R2D-nonfinite-graph-node-runtime-v1",
   exposed_nonfinite_node_fails_exit_2:true,stdout_prefix_parity:true,no_file_side_effects:true,
   native_stderr:nativeError,stderr_full_stacktrace_parity:false,
   dual_C11_numeric_error:true,compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] R2D unhandled non-finite node exit2 before map return: PE64 vs both C11");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});