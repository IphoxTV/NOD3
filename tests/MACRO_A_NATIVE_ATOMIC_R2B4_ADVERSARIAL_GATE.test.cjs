"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=17000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function begin(exe,args,cwd){
 const proc=cp.spawn(exe,args,{cwd,windowsHide:true,stdio:["pipe","pipe","pipe"]});
 let stdout="",stderr="";
 proc.stdout.on("data",x=>{stdout+=x.toString()});
 proc.stderr.on("data",x=>{stderr+=x.toString()});
 const closed=new Promise((resolve,reject)=>{
  proc.once("error",reject);
  proc.once("close",(status,signal)=>resolve({status,signal,stdout,stderr}));
 });
 return {proc,closed};
}
const stopAll=async xs=>{
 for(const p of xs)if(p){try{p.proc.stdin.end();p.proc.kill()}catch{}}
 await Promise.allSettled(xs.filter(Boolean).map(x=>x.closed));
};
test("N3TIR71 atomic: 8 writers, 64 exclusive collision slots, locked destination preservation",async()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r2b4_atomic_adversarial");fs.mkdirSync(dir,{recursive:true});
 const running=[];
 try{
  const base=path.join(root,"examples","general_ir");
  const outputs={};
  for(const [filename,name]of [
   ["native_atomic_concurrent_writer.n3","race"],
   ["native_atomic_paused_writer.n3","paused"],
   ["native_atomic_target_holder.n3","holder"],
   ["native_atomic_blocked_rename.n3","blocked"]
  ]){
   const exe=path.join(dir,name+".exe"),source=path.join(base,filename);
   const r=run(cc,["--ir43-native-tagged",source,exe],dir);
   assert.equal(r.status,0,filename+" compile "+r.stdout+"\n"+r.stderr);
   outputs[name]=exe;
  }
  // Eight independent writers: each final file must be one complete value.
  const race=path.join(dir,"concurrent");fs.mkdirSync(race,{recursive:true});
  fs.writeFileSync(path.join(race,"race.txt"),"INITIAL");
  const payloads=Array.from({length:8},(_,i)=>String(i).repeat(400)+"_writer_"+i);
  const writers=payloads.map(v=>begin(outputs.race,[v],race));running.push(...writers);
  for(const w of writers)w.proc.stdin.end();
  const results=await Promise.all(writers.map(w=>w.closed));
  for(const [i,x]of results.entries()){
   assert.equal(x.status,0,"writer "+i+" status "+x.status+" "+x.stdout+" "+x.stderr);
   assert.match(x.stdout,/^(true\r?\nnil|false\r?\nreplace_failed)\r?\n$/,"writer "+i+" result");
  }
  const final=fs.readFileSync(path.join(race,"race.txt"),"utf8");
  assert.ok(payloads.includes(final),"writer outputs interleaved or truncated");
  assert.ok(results.some(x=>/^true/.test(x.stdout)),"no atomic writer committed");
  assert.equal(fs.readdirSync(race).filter(x=>x.includes(".nod3tmp.")).length,0,"concurrent temp leaked");

  // Controlled collision: child waits on stdin before running atomic.
  const collision=path.join(dir,"collision");fs.mkdirSync(collision,{recursive:true});
  const initial=path.join(collision,"collision.txt");
  fs.writeFileSync(initial,"ORIGINAL");
  const single=begin(outputs.paused,["REPLACED_1"],collision);running.push(single);
  assert.ok(Number.isSafeInteger(single.proc.pid));
  const prefix="collision.txt.nod3tmp."+single.proc.pid.toString(16).padStart(8,"0")+".";
  const stale=path.join(collision,prefix+"00");
  fs.writeFileSync(stale,"KEEP_COLLIDING_STALE",{flag:"wx"});
  single.proc.stdin.end();
  const singleResult=await single.closed;
  assert.equal(singleResult.status,0,"single collision "+singleResult.stdout+" "+singleResult.stderr);
  assert.equal(singleResult.stdout.replace(/\r\n/g,"\n"),"true\nnil\n","should retry attempt 01");
  assert.equal(fs.readFileSync(initial,"utf8"),"REPLACED_1");
  assert.equal(fs.readFileSync(stale,"utf8"),"KEEP_COLLIDING_STALE","foreign temp changed");
  assert.deepEqual(fs.readdirSync(collision).filter(x=>x.includes(".nod3tmp.")&&x!==path.basename(stale)),[]);

  // All 64 names already reserved => return temp_open_failed without
  // ever touching the original destination or deleting someone else's temp.
  fs.writeFileSync(initial,"PRESERVE_ME");
  const exhausted=begin(outputs.paused,["MUST_NOT_COMMIT"],collision);running.push(exhausted);
  assert.ok(Number.isSafeInteger(exhausted.proc.pid));
  const exhaustedPrefix="collision.txt.nod3tmp."+exhausted.proc.pid.toString(16).padStart(8,"0")+".";
  const occupied=[];
  for(let i=0;i<64;i++){
   const file=path.join(collision,exhaustedPrefix+i.toString(16).padStart(2,"0"));
   fs.writeFileSync(file,"STORED_"+i,{flag:"wx"});occupied.push(file);
  }
  exhausted.proc.stdin.end();
  const fail=await exhausted.closed;
  assert.equal(fail.status,0,"collision exhaustion process "+fail.stdout+" "+fail.stderr);
  assert.equal(fail.stdout.replace(/\r\n/g,"\n"),"false\ntemp_open_failed\n");
  assert.equal(fs.readFileSync(initial,"utf8"),"PRESERVE_ME");
  for(const [i,p]of occupied.entries())assert.equal(fs.readFileSync(p,"utf8"),"STORED_"+i,"stale temp rewritten "+i);

  // A separate process opens target exclusively: MoveFileExA must fail,
  // and the old bytes must survive. Once released replacement succeeds.
  const locked=path.join(dir,"locked");fs.mkdirSync(locked,{recursive:true});
  const target=path.join(locked,"blocked.txt");fs.writeFileSync(target,"BEFORE");
  const holder=begin(outputs.holder,[],locked);running.push(holder);
  const ready=await Promise.race([
   new Promise((resolve,reject)=>{let out="";holder.proc.stdout.on("data",x=>{out+=x.toString();if(out.includes("true"))resolve(out)});holder.proc.once("error",reject);}),
   new Promise((_,reject)=>setTimeout(()=>reject(Error("lock holder not ready")),4000))
  ]);
  assert.match(ready,/true/);
  const busy=run(outputs.blocked,[],locked);
  assert.equal(busy.status,0,"replace while locked "+busy.stdout+" "+busy.stderr);
  assert.equal(busy.stdout.replace(/\r\n/g,"\n"),"false\nreplace_failed\n");
  // The exclusive lock also disallows reading the target during the hold.
  holder.proc.stdin.end();
  const stopped=await holder.closed;assert.equal(stopped.status,0);
  assert.equal(fs.readFileSync(target,"utf8"),"BEFORE","locked target corrupted");
  assert.equal(fs.readdirSync(locked).filter(x=>x.includes(".nod3tmp.")).length,0,"replace failure left temp");
  const after=run(outputs.blocked,[],locked);
  assert.equal(after.status,0,"post-release "+after.stdout);
  assert.equal(after.stdout.replace(/\r\n/g,"\n"),"true\nnil\n");
  assert.equal(fs.readFileSync(target,"utf8"),"REPLACED");
  assert.equal(fs.readdirSync(locked).filter(x=>x.includes(".nod3tmp.")).length,0);

  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  const receipt={status:"PASS",schema:"NOD3-R2B4-atomic-adversarial-v1",
    concurrent_writers:8,complete_committed_file:true,no_interleaved_bytes:true,
    create_new_collision_retries:true,all_64_collisions_preserve_target:true,
    competing_stale_temp_untouched:true,locked_destination_replacement_rejected:true,
    release_then_replace:true,no_transient_leaks_on_handled_failures:true,
    compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_ATOMIC_R2B4_ADVERSARIAL_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] N3TIR71: 8 writers atomic, 64 temp collisions, locked old file preserved, no temp leaks");
 }finally{
  await stopAll(running);
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:200});
 }
});