"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe"),dir=path.join(build,"macro_a_r42_diag");
test("R4.2 inspect which file-op combination fails compile",()=>{
 fs.mkdirSync(dir,{recursive:true});
 try{
  const cases=[
   ['simple','print("hello");'],
   ['trywrite','let r:map=try_write_text("simple.txt","hello"); print(r["ok"]);'],
   ['tryread','let r:map=try_read_text("simple.txt"); print(r["ok"]);'],
   ['fileexists','print(file_exists("simple.txt"));'],
   ['write','print(write_text("simple.txt","hello"));'],
   ['read','print(read_text("simple.txt"));'],
   ['atomic','let r:map=try_write_text_atomic("simple.txt","hello");print(r["ok"]);'],
   ['combo','let w:map=try_write_text("simple.txt","hello");print(w["ok"]);let r:map=try_read_text("simple.txt");print(r["ok"]);print(file_exists("simple.txt"));'],
  ];
  const results=[];
  for(const mode of ["--ir43-native-tagged","--ir79-native-auto-gc-aslr-unwind"]){
   for(const [name,body] of cases){
    const src=path.join(dir,mode.includes('ir79')?'u':'l','p'+name+'.n3'),exe=src+'.exe';
    fs.mkdirSync(path.dirname(src),{recursive:true});fs.writeFileSync(src,'fn main()->int { '+body+' return 0; }\n');
    const r=cp.spawnSync(cc,[mode,src,exe],{cwd:dir,encoding:"utf8",windowsHide:true,timeout:9000});
    results.push({mode,name,status:r.status,err:r.stderr?.trim()});
   }
  }
  console.log("R4.2 OP DIAG "+JSON.stringify(results));
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:3,retryDelay:100});}
});