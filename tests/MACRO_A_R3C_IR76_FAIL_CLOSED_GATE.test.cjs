"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=13000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:800000});
test("IR76-ASLR+unwind negative graph admission: no overwritten executable on rejection",()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3c_ir76_failclosed");
 fs.mkdirSync(work,{recursive:true});
 try{
  const examples=[
   {name:"nodes17",graph:'app "nodes"\nin! x : num[0..5] = 0\n'+Array.from({length:16},(_,i)=>'v! n'+(i+1)+' = '+(i?'n'+i:'x')+' + 1').join("\n")+"\n",
    program:'graph "g.n3" as g;\nfn main()->int { let result: map = g(1); print(result["n16"]); return 0; }\n',
    diagnostic:/16 nodes|4 input or seek axes/},
   {name:"inputs5",graph:'app "five"\n'+Array.from({length:5},(_,i)=>'in! x'+(i+1)+' : num[0..10] = 0').join("\n")+
     '\nv! z = x1 + x2 + x3 + x4 + x5\n',
    program:'graph "g.n3" as g;\nfn main()->int { let result: map = g(1,2,3,4,5); print(result["z"]); return 0; }\n',
    diagnostic:/16 nodes|4 input or seek axes/},
   {name:"graphs5",graph:'app "simple"\nin! x : num[0..5] = 0\nv! y = x * 2\n',
    program:Array.from({length:5},(_,i)=>'graph "g.n3" as g'+i+';').join("\n")+
      '\nfn main()->int { print(g0(2)["y"]); return 0; }\n',
    diagnostic:/4 graph modules/},
   {name:"functions33",graph:'app "simple"\nin! x : num[0..5] = 0\nv! y = x * 2\n',
    program:Array.from({length:33},(_,i)=>"fn extra"+i+"()->int {return 1;}").join("\n")+
      "\nfn main()->int { return 0; }\n",
    diagnostic:/function|too many|maximum|limit/i}
  ];
  const results=[];
  for(const ex of examples){
   const dir=path.join(work,ex.name);fs.mkdirSync(dir,{recursive:true});
   fs.writeFileSync(path.join(dir,"g.n3"),ex.graph);
   fs.writeFileSync(path.join(dir,"main.n3"),ex.program);
   const dest=path.join(dir,"valuable.exe"),sentinel=Buffer.from("IR76_NO_REPLACE_"+ex.name);
   fs.writeFileSync(dest,sentinel);
   const original=sha(dest);
   const r=run(cc,["--ir76-native-aslr-unwind",path.join(dir,"main.n3"),dest],dir);
   const diagnostics=(r.stdout+"\n"+r.stderr);
   assert.notEqual(r.status,0,ex.name+" was compiled despite unsupported graph profile");
   assert.match(diagnostics,ex.diagnostic,ex.name+" missing explicit graph diagnostic: "+diagnostics);
   assert.equal(sha(dest),original,ex.name+" overwrote existing destination on failure");
   results.push({name:ex.name,exit_code:r.status,diagnostic:diagnostics.trim().slice(0,900),output_exe_preserved:true});
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3C_IR76_FAIL_CLOSED_GATE.json"),JSON.stringify({
   status:"PASS",schema:"NOD3-R3C-ir76-negative-admission-v1",cases:results,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] N3TIR76 ASLR+unwind 4 invalid programs rejected with output EXEs preserved");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});