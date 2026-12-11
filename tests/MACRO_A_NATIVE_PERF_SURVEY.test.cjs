"use strict";
/* N3TIR50 reproducible, non-acceptance performance survey. Windows process
 * wall time includes launch overhead. Source and compiler hashes recorded.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const build=path.join(root,"build_general","unified");
const compiler=path.join(build,"nod3c_unified.exe");
const digest=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
function run(bin,args,cwd,timeout=12000){
 const begin=process.hrtime.bigint();
 const result=cp.spawnSync(bin,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:256000});
 return {status:result.status,signal:result.signal,stdout:result.stdout||"",
   stderr:result.stderr||"",ms:Number(process.hrtime.bigint()-begin)/1e6};
}
function keyFn(){
 const body=[
 'fn key(n:int)->str {','  var s:str = "";','  var i:int = 0;',
 '  var current:int = n;',
 '  while (i < 5) {','    let d:int = current % 10;'
 ];
 for(let d=0;d<10;d++)body.push('    if (d == '+d+') { s = "'+d+'" + s; }');
 body.push('    current = (current - d) / 10;','    i = i + 1;',
    '  }','  return s;','}','');
 return body.join("\n");
}
function mapProgram(n,read){
 const body=[
 'fn main()->int{',' let m:map=map();',' var i:int=0;',
 ' while(i<'+n+') {set(m,key(i),i);i=i+1;}',
 ' var checksum:int=0;'
 ];
 if(read)body.push(' i=0;',' while(i<'+n+') {',
  '  checksum=checksum+get(m,key(i));','  i=i+1;',' }');
 body.push(' print(len(m));',' print(checksum);',' return 0;','}','');
 return keyFn()+body.join("\n");
}
function gcProgram(n){
 return [
 'fn main()->int{',' let keep:list=list("persist");',' var i:int=0;',
 ' while(i<'+n+') {',
 '   { let transient:list=list("small"+"heap"); }',
 '   i=i+1;',' }',
 ' let before:num=memory_used();',' let freed:num=gc();',
 ' print(len(keep));',' print(freed>0);',
 ' print(memory_used()<before);',' print(keep[0]);',
 ' return 0;','}',''
 ].join("\n");
}
const median=v=>{const a=[...v].sort((x,y)=>x-y);return a[Math.floor(a.length/2)]};
test("N3TIR50 map insert/read and GC survey with three Windows process samples",()=>{
 assert.ok(fs.existsSync(compiler),"NOD3 compiler absent");
 const dir=path.join(build,"macro_a_perf_survey");fs.mkdirSync(dir,{recursive:true});
 const rows=[];
 try{
  for(const mode of ["map-insert","map-insert-read","explicit-gc"]){
   const sizes=mode==="explicit-gc"?[256,1024,4096]:[256,1024,4096,8192];
   for(const n of sizes){
    const name=mode+"_"+n,source=path.join(dir,name+".n3"),exe=path.join(dir,name+".exe");
    fs.writeFileSync(source,mode==="explicit-gc"?gcProgram(n):mapProgram(n,mode==="map-insert-read"));
    const cc=run(compiler,["--ir43-native-tagged",source,exe],dir,14000);
    assert.equal(cc.status,0,name+" compile "+cc.stderr);
    const times=[];
    for(let i=0;i<3;i++){
     const x=run(exe,[],dir,19000);
     assert.equal(x.status,0,name+" exit "+x.signal+" "+x.stderr);
     const expected=mode==="explicit-gc"?
      "1\ntrue\ntrue\npersist\n":
      n+"\n"+(mode==="map-insert"?"0":String(n*(n-1)/2))+"\n";
     assert.equal(x.stdout.replace(/\r\n/g,"\n"),expected,name+" output");
     if(i>0)times.push(Math.round(x.ms*1000)/1000);
    }
    rows.push({mode,n,median_ms:median(times),
     min_ms:Math.min(...times),max_ms:Math.max(...times),
     samples_ms:times,exe_bytes:fs.statSync(exe).size,
     source_sha256:digest(source)});
    console.log("["+mode+"] n="+n+" median="+median(times).toFixed(2)+"ms");
   }
  }
  const rec={schema:"N3TIR50-performance-survey-v1",status:"PASS",
    mode:"Windows process wall-time including spawn overhead, not CPU-only",
    repetitions:2,warmup_runs:1,compiler_sha256:digest(compiler),rows,
    interpretation:"Trend evidence only; no N3TIR49 speedup without old build same machine",
    candidate_bottlenecks:[
     "map lookup scans all keys",
     "GC nested references rescan allocation linked list",
     "key generation makes transient strings and affects map timing"]};
  fs.writeFileSync(path.join(build,"MACRO_A_NATIVE_PERF_SURVEY.json"),
   JSON.stringify(rec,null,2)+"\n");
 }finally{
  fs.rmSync(dir,{recursive:true,force:true,maxRetries:6,retryDelay:100});
 }
});
