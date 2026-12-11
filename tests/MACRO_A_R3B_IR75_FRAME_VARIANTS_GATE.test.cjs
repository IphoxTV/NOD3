"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=20000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
const sourceWithVars=(n)=>"fn main()->int {\n"+Array.from({length:n},(_,i)=>"let x"+i+":int="+i+";").join("\n")+"\nreturn x"+(n-1)+";\n}\n";
test("IR75 unwind frame variants and frontend function limit fail-closed",()=>{
 const frozen={gp:sha(gp),zip:sha(zip)},d=path.join(build,"macro_a_r3b_ir75_boundaries");
 fs.mkdirSync(d,{recursive:true});
 try{
  assert.ok(vc);
  const sourceProbe=path.join(root,"tests","fixtures","ir75_virtual_unwind_probe.c"),probe=path.join(d,"probe.exe"),bat=path.join(d,"probe.cmd");
  fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+sourceProbe+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",bat],root,24000);
  assert.equal(r.status,0,"harness build "+r.stdout+"\n"+r.stderr);
  const passes=[];
  for(const n of [1,5,12,23]){
   const src=path.join(d,"v"+n+".n3"),exe=path.join(d,"v"+n+".exe");
   fs.writeFileSync(src,sourceWithVars(n));
   r=run(cc,["--ir75-native-unwind",src,exe],d);
   assert.equal(r.status,0,"IR75 "+n+" variables failed "+r.stdout+"\n"+r.stderr);
   const loaded=run(exe,[],d);assert.equal(loaded.status,n-1,"IR75 locals "+n+" runtime "+loaded.stderr);
   const probeRun=run(probe,[exe],d);
   assert.equal(probeRun.status,0,"RtlVirtualUnwind locals "+n+" "+probeRun.stdout+"\n"+probeRun.stderr);
   assert.match(probeRun.stdout,/unwind PASS/);
   passes.push({locals:n,exit_code:loaded.status,probe:probeRun.stdout.trim()});
  }
  fs.copyFileSync(path.join(root,"examples","general","graphs","parabola.n3"),path.join(d,"g.n3"));
  const rejects=[
   ["too_many_vars",sourceWithVars(28),/function 0 frame exceeds 240 bytes/],
   ["big_second_fn",'fn small()->int {return 3;}\n'+sourceWithVars(28),/function 1 frame exceeds 240 bytes/],
   ["too_many_functions",Array.from({length:33},(_,i)=>
      "fn extra"+i+"()->int { return 1; }").join("\n")+
      "\nfn main()->int { return 0; }\n",/function|too many|limit|maximum/i]
  ];
  for(const [name,src,diagnostic]of rejects){
   const file=path.join(d,name+".n3"),exe=path.join(d,name+".exe"),keep=Buffer.from("IR75_EXISTING_EXE_PRESERVE_"+name);
   fs.writeFileSync(file,src);fs.writeFileSync(exe,keep);
   r=run(cc,["--ir75-native-unwind",file,exe],d);
   assert.notEqual(r.status,0,name+" unsupported source accepted");
   assert.match(r.stdout+"\n"+r.stderr,diagnostic,name+" diagnostic");
   assert.deepEqual(fs.readFileSync(exe),keep,name+" failed IR75 compile overwrote EXE");
  }
  assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3B_IR75_FRAME_VARIANTS_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3B-IR75-frame-variants-v1",
   profiles:passes,fail_closed_rejections:rejects.map(x=>x[0]),
   real_RtlVirtualUnwind_invoked:true,still_no_real_fault_unwind:true,
   gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR75 4 frames recovered by RtlVirtualUnwind + 3 invalid cases incl >32 frontend functions preserve EXEs");
 }finally{fs.rmSync(d,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});