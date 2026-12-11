"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process");
const root=path.resolve(__dirname,".."),b=path.join(root,"build_general","unified"),cc=path.join(b,"nod3c_unified.exe");
const run=(exe,args,cwd)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:8000,maxBuffer:500000});
test("R2D diagnostic operator isolation: no assertion is used as a release signal",()=>{
 const w=path.join(b,"r2d_safe_div_diag");fs.mkdirSync(w,{recursive:true});
 try{
  for(const [name,graph,call]of [
   ["fixed","v! quotient = numerator / denominator\nv! guarded = quotient + 17","safe(4,1)"],
   ["safe_finite","v! quotient = numerator /? denominator\nv! guarded = quotient + 17","safe(4,1)"],
   ["fallback_finite","v! quotient = numerator / denominator\nv! guarded = quotient ?: 17","safe(4,1)"],
   ["safe_zero","v! quotient = numerator /? denominator\nv! guarded = quotient ?: 17","safe(4,0)"],
   ["safe_only_zero","v! quotient = numerator /? denominator\nv! guarded = 7","safe(4,0)"],
   ["fallback_zero","v! quotient = numerator / denominator\nv! guarded = quotient ?: 17","safe(4,0)"],
   ["fallback_literal","v! quotient = numerator / denominator\nv! guarded = 0 ?: 17","safe(4,1)"]
  ]){
   const gfile=path.join(w,"testgraph.n3"),program=path.join(w,"test.n3"),exe=path.join(w,name+".exe");
   fs.writeFileSync(gfile,'app "diag"\nin! numerator : num[-100..100] = 0\nin! denominator : num[-2..2] = 0\n'+graph+'\n');
   fs.writeFileSync(program,'graph "testgraph.n3" as safe;\nfn main()->int { print("start"); let v: map = '+call+'; print("result", v["guarded"]); return 0; }\n');
   const c=run(cc,["--ir43-native-tagged",program,exe],w);
   const r=c.status===0?run(exe,[],w):null;
   console.log(name,JSON.stringify({compile:c.status,diagnostic:(c.stdout+"\n"+c.stderr).slice(0,150),exit:r?.status,stdout:r?.stdout,stderr:r?.stderr}));
  }
 }finally{fs.rmSync(w,{recursive:true,force:true,maxRetries:8,retryDelay:120});}
});