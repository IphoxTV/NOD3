"use strict";
/* Negative UTF-8 strictness of opt-in IR80: compiler must reject malformed
 * byte literals OR native runtime returns invalid_path and leaves disk intact.
 * No reliance on ANSI codepage. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),bin=path.join(root,"build_general","r42_cmake_build","Release","nod3c_unified_r42.exe");
const work=path.join(root,"build_general","unified","macro_a_r43_unicode_negative");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(e,args,cwd,t=12000)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function exe(name,body,cwd=work){const src=path.join(work,name+".n3"),dest=path.join(work,name+".exe");fs.writeFileSync(src,body);const r=run(bin,["--ir80-native-unicode-files",src,dest],cwd);return {r,src,dest};}
const norm=s=>s.replace(/\r\n/g,"\n");
test("R4.3 IR80 rejects invalid UTF-8, overlong Unicode path and missed file without mutating disk",()=>{
 fs.mkdirSync(work,{recursive:true});
 try{
  const cases=[
   ["overlong_2",Buffer.from([0xc0,0xaf])],
   ["stray_continuation",Buffer.from([0x80])],
   ["utf8_surrogate",Buffer.from([0xed,0xa0,0x80])],
   ["too_large_codepoint",Buffer.from([0xf4,0x90,0x80,0x80])],
   ["truncated_4",Buffer.from([0xf0,0x9f,0x92])],
   ["overlong_nul",Buffer.from([0xc0,0x80])]
  ];
  const results=[];
  for(const [tag,bytes] of cases){
   const wd=path.join(work,tag);fs.mkdirSync(wd,{recursive:true});fs.writeFileSync(path.join(wd,"sentinel"),"DO_NOT_TOUCH");
   const head=Buffer.from('fn main()->int { let a:map=try_write_text("a','utf8');
   const tail=Buffer.from('x.txt","BAD");print(a["ok"]);print(a["error"]);print(file_exists("ax.txt"));return 0; }\n','utf8');
   const {r,src,dest}=exe(tag,Buffer.concat([head,bytes,tail]));
   if(r.status===0){
    const runtime=run(dest,[],wd);
    assert.equal(runtime.status,0,tag+" runtime failure "+runtime.stdout+" "+runtime.stderr);
    assert.equal(norm(runtime.stdout),"false\ninvalid_path\nfalse\n",tag+" runtime should reject malformed UTF8");
    assert.deepEqual(fs.readdirSync(wd),["sentinel"],tag+" unexpected altered file created");
    results.push({tag,rejected_at:"runtime",bytes:bytes.toString("hex")});
   }else{
    assert.equal(r.status,2,tag+" compile failure code");
    assert.ok(!fs.existsSync(dest),tag+" invalid compilation produced EXE");
    assert.deepEqual(fs.readdirSync(wd),["sentinel"]);
    results.push({tag,rejected_at:"frontend",bytes:bytes.toString("hex")});
   }
   assert.equal(fs.readFileSync(path.join(wd,"sentinel"),"utf8"),"DO_NOT_TOUCH");
  }
  const wd=path.join(work,"other");fs.mkdirSync(wd,{recursive:true});
  for(const [tag,body,expected] of [
   ["missing_unicode",'let r:map=try_read_text("不存在.txt");print(r["ok"]);print(r["error"]);print(file_exists("不存在.txt"));',"false\nnot_found\nfalse\n"],
   ["empty_path",'let r:map=try_write_text("","x");print(r["ok"]);print(r["error"]);',"false\ninvalid_path\n"],
   ["long_path",'let r:map=try_write_text("'+("a".repeat(260))+'.txt","x");print(r["ok"]);print(r["error"]);',"false\ninvalid_path\n"],
   ["atomic_too_long",'let r:map=try_write_text_atomic("'+("a".repeat(240))+'.txt","x");print(r["ok"]);print(r["error"]);',"false\ninvalid_path\n"]
  ]){
   const {r,dest}=exe(tag,'fn main()->int { '+body+'return 0; }\n');
   assert.equal(r.status,0,tag+" emit "+r.stderr);
   const q=run(dest,[],wd);
   assert.equal(q.status,0,tag+" runtime "+q.stderr);
   assert.equal(norm(q.stdout),expected,tag+" output");
   assert.deepEqual(fs.readdirSync(wd),[],tag+" emitted files unexpectedly");
   results.push({tag,rejected_at:"runtime",expected});
  }
  const nested=path.join(work,"nested");fs.mkdirSync(path.join(nested,"café"),{recursive:true});
  const src=exe("nested_unicode",'fn main()->int { let r:map=try_write_text_atomic("café/日本語🙂.txt","UTF8 ✓");print(r["ok"]);return 0; }\n');
  assert.equal(src.r.status,0,src.r.stderr);
  const runNested=run(src.dest,[],nested);
  assert.equal(runNested.status,0,"nested Unicode "+runNested.stderr);
  assert.equal(norm(runNested.stdout),"true\n");
  assert.equal(fs.readFileSync(path.join(nested,"café","日本語🙂.txt"),"utf8"),"UTF8 ✓");
  assert.deepEqual(fs.readdirSync(path.join(nested,"café")),["日本語🙂.txt"]);
  console.log("[PASS R4.3 strict UTF8] "+JSON.stringify(results));
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:7,retryDelay:100});}
});