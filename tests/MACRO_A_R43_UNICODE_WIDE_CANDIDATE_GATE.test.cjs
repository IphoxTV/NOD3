"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process");
const root=path.resolve(__dirname,".."),bin=path.join(root,"build_general","r42_cmake_build","Release","nod3c_unified_r42.exe"),work=path.join(root,"build_general","unified","macro_a_r43_wide_candidate_probe");
const run=(e,args,cwd,t=10000)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function compile(name,body){const src=path.join(work,name+".n3"),exe=path.join(work,name+".exe");fs.writeFileSync(src,"fn main()->int { "+body+" return 0; }\n","utf8");const r=run(bin,["--ir80-native-unicode-files",src,exe],work);assert.equal(r.status,0,name+" compile "+r.stdout+"\n"+r.stderr);return exe;}
test("R4.3 IR80 candidate: real UTF-8 filenames via WinAPI-W direct, fallible, atomic, lock",()=>{
 fs.mkdirSync(work,{recursive:true});
 try{
  let results=[];
  for(const [i,name] of ["café.txt","日本語.txt","emoji_🙂.txt"].entries()){
   const cwd=path.join(work,"wd"+i);fs.mkdirSync(cwd,{recursive:true});
   const q=JSON.stringify(name);
   const exe=compile("normal"+i,'let w:map=try_write_text('+q+',"hello"); print(w["ok"]);print(w["error"]==nil);let r:map=try_read_text('+q+');print(r["ok"]);print(r["value"]); print(file_exists('+q+'));');
   const r=run(exe,[],cwd);
   assert.equal(r.status,0,name+" runtime "+r.stdout+"\n"+r.stderr+" "+r.error);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"true\ntrue\ntrue\nhello\ntrue\n",name+" return");
   assert.equal(fs.readFileSync(path.join(cwd,name),"utf8"),"hello");
   assert.deepEqual(fs.readdirSync(cwd),[name]);results.push({name,normal:true});
  }
  for(const [i,name] of ["café.txt","日本語.txt","emoji_🙂.txt"].entries()){
   const cwd=path.join(work,"atomic"+i);fs.mkdirSync(cwd,{recursive:true});
   fs.writeFileSync(path.join(cwd,name),"BEFORE","utf8");
   const q=JSON.stringify(name),exe=compile("atomic"+i,'let a:map=try_write_text_atomic('+q+',"AFTER");print(a["ok"]);print(a["error"]==nil);');
   const r=run(exe,[],cwd);
   assert.equal(r.status,0,name+" atomic runtime "+r.stdout+"\n"+r.stderr+" "+r.error);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"true\ntrue\n");
   assert.equal(fs.readFileSync(path.join(cwd,name),"utf8"),"AFTER");
   assert.deepEqual(fs.readdirSync(cwd),[name]);results.push({name,atomic:true});
  }
  for(const [i,name] of ["café.lock","日本語.lock","emoji_🙂.lock"].entries()){
   const cwd=path.join(work,"lock"+i);fs.mkdirSync(cwd,{recursive:true});
   const q=JSON.stringify(name),exe=compile("lock"+i,'let a:map=try_claim_file_lock('+q+',0);print(a["ok"]);print(a["error"]==nil);');
   const r=run(exe,[],cwd);
   assert.equal(r.status,0,name+" lock runtime "+r.stdout+"\n"+r.stderr+" "+r.error);
   assert.equal(r.stdout.replace(/\r\n/g,"\n"),"true\ntrue\n");
   assert.equal(fs.statSync(path.join(cwd,name)).size,0);assert.deepEqual(fs.readdirSync(cwd),[name]);results.push({name,lock:true});
  }
  const b=fs.readFileSync(path.join(work,"normal0.exe"));
  for(const name of ["CreateFileW","MultiByteToWideChar"])
   assert.ok(b.includes(Buffer.from(name+"\0","ascii")),"missing Unicode import "+name);
  assert.ok(!b.includes(Buffer.from("CreateFileA\0","ascii")),"wrong ANSI path import");
  console.log("[R4.3 CANDIDATE PASS] "+JSON.stringify(results));
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:7,retryDelay:100});}
});