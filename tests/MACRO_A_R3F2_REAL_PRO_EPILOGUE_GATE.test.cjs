"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3.F2 true Win64 INT3 over four canonical frame sizes, prologue and epilogue instruction boundaries",()=>{
 assert.ok(vc);
 const baseline={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r3f2_proepilogue");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const probe=path.join(dir,"probe.exe"),batch=path.join(dir,"build.cmd");
  fs.writeFileSync(batch,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+
   path.join(root,"tests","fixtures","ir80_real_prologue_epilogue_probe.c")+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",batch],dir,29000);
  assert.equal(r.status,0,"harness build "+r.stdout+" "+r.stderr);
  const results=[];
  for(const count of [1,5,12,23]){
   const source=path.join(dir,"leaf_"+count+".n3"),exe=path.join(dir,"leaf_"+count+".exe");
   const decl=Array.from({length:count},(_,i)=>"let x"+i+":int="+(i===count-1?7:0)+";").join(" ");
   fs.writeFileSync(source,"fn leaf()->int { "+decl+" return x"+(count-1)+"; }\nfn main()->int { print(leaf()); return 0; }\n");
   r=run(cc,["--ir79-native-auto-gc-aslr-unwind",source,exe],dir);
   assert.equal(r.status,0,"IR79 leaf compile "+count+" "+r.stdout+" "+r.stderr);
   r=run(exe,[],dir);
   assert.equal(r.status,0,"IR79 leaf execution "+count+" "+r.stdout+" "+r.stderr);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"7\n");
   const expectedFrame=Math.ceil((count*8+48)/16)*16;
   const result=run(probe,[exe,String(expectedFrame)],dir,15000);
   assert.equal(result.status,0,"real INT3 unwind frame="+expectedFrame+" "+result.stdout+"\n"+result.stderr+" signal="+result.signal);
   assert.match(result.stdout,new RegExp("real Win64 INT3 PASS prologue=8 epilogue=7 frame="+expectedFrame));
   results.push({locals:count,frame:expectedFrame,prologue_sites:8,epilogue_sites:7,source_sha256:sha(source)});
  }
  assert.equal(sha(cc),baseline.cc);assert.equal(sha(gp),baseline.gp);assert.equal(sha(zip),baseline.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3F2-real-prologue-epilogue-boundaries-v2",
   mode:"--ir79-native-auto-gc-aslr-unwind",profiles:results,
   real_INT3_prologue_sites:32,real_INT3_epilogue_sites:28,real_INT3_total:60,
   real_RtlVirtualUnwind:true,frames_verified:[64,96,144,240],
   full_SEH_and_all_function_sites_qualified:false,compiler_sha256:baseline.cc,gp36_sha256:baseline.gp,gp36_zip_sha256:baseline.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3F2_REAL_PRO_EPILOGUE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R3.F2] four Win64 frame sizes x (8 prologue + 7 epilogue) = 60 real INT3; GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});