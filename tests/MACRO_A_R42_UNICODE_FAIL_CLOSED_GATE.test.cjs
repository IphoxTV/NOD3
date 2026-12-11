"use strict";
/* R4.2: opt-in IR79 fail-closed guard for UTF-8 paths while WinAPI-A
 * remains in use. Until a fully qualified CreateFileW/MoveFileExW
 * backend exists, neither success-on-mojibake nor corruption is allowed.
 * Historical --ir43-native-tagged is intentionally not mutated. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),
 path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe");
const zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(ex,args,cwd,t=14000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
const norm=s=>s.replace(/\r\n/g,"\n");
const mode="--ir79-native-auto-gc-aslr-unwind";
test("R4.2 IR79 UTF-8 paths fail closed without creating mojibake files or clobbering Unicode originals",()=>{
 const hash={cc:sha(cc),gp:sha(gp),zip:sha(zip)},dir=path.join(build,"macro_a_r42_unicode_failclosed");
 fs.mkdirSync(dir,{recursive:true});
 try{
  const names=["café.txt","日本語.txt","emoji_🙂.txt"];
  const results=[];
  for(const [i,name] of names.entries()){
   const wd=path.join(dir,"case"+i),src=path.join(dir,"case"+i+".n3"),exe=path.join(dir,"case"+i+".exe");
   fs.mkdirSync(wd,{recursive:true});
   fs.writeFileSync(path.join(wd,name),"ORIGINAL_UTF8_🙂","utf8");
   fs.writeFileSync(path.join(wd,"untouched.txt"),"SENTINEL");
   const lockName=name+".lock",lit=JSON.stringify(name),lock=JSON.stringify(lockName);
   const code=[
     "fn main()->int {",
     "let w:map=try_write_text("+lit+",\"BAD\");",
     "print(w[\"ok\"]); print(w[\"error\"]);",
     "let r:map=try_read_text("+lit+");",
     "print(r[\"ok\"]); print(r[\"error\"]);",
     "let a:map=try_write_text_atomic("+lit+",\"BAD\");",
     "print(a[\"ok\"]); print(a[\"error\"]);",
     "let l:map=try_claim_file_lock("+lock+",0);",
     "print(l[\"ok\"]); print(l[\"error\"]);",
     "print(file_exists("+lit+"));",
     "return 0; }",""
   ].join("\n");
   fs.writeFileSync(src,code,"utf8");
   const c=run(cc,[mode,src,exe],dir);
   assert.equal(c.status,0,"emit "+name+" "+c.stderr);
   const r=run(exe,[],wd);
   assert.equal(r.status,0,"runtime "+name+" "+r.stderr+" "+r.stdout);
   const output="false\ninvalid_path\nfalse\ninvalid_path\nfalse\ninvalid_path\nfalse\ninvalid_path\nfalse\n";
   assert.equal(norm(r.stdout),output,name+" validation");
   assert.equal(fs.readFileSync(path.join(wd,name),"utf8"),"ORIGINAL_UTF8_🙂",name+" was overwritten");
   assert.equal(fs.readFileSync(path.join(wd,"untouched.txt"),"utf8"),"SENTINEL");
   assert.deepEqual(fs.readdirSync(wd).sort(),[name,"untouched.txt"].sort(),name+" created unexpected mojibake/lock/temp file");
   results.push({path:name,failed_apis:5,real_unicode_original_preserved:true});
  }
  const direct=[
   ["write",'print(write_text("café.txt","FAIL"));'],
   ["append",'print(append_text("café.txt","FAIL"));'],
   ["read",'print(read_text("café.txt"));']
  ];
  for(const [name,body] of direct){
   const cwd=path.join(dir,"direct_"+name),src=path.join(dir,"direct_"+name+".n3"),exe=path.join(dir,"direct_"+name+".exe");
   fs.mkdirSync(cwd,{recursive:true});
   fs.writeFileSync(path.join(cwd,"café.txt"),"BEFORE");
   fs.writeFileSync(src,"fn main()->int { "+body+" return 0; }\n");
   const c=run(cc,[mode,src,exe],dir);assert.equal(c.status,0,"direct "+name+" compile "+c.stderr);
   const r=run(exe,[],cwd);
   assert.equal(r.status,2,"direct "+name+" must reject non-ASCII path");
   assert.equal(norm(r.stdout),"");
   assert.deepEqual(fs.readdirSync(cwd),["café.txt"]);
   assert.equal(fs.readFileSync(path.join(cwd,"café.txt"),"utf8"),"BEFORE");
  }
  const ascii=path.join(dir,"ascii"),src=path.join(dir,"ascii.n3"),exe=path.join(dir,"ascii.exe");
  fs.mkdirSync(ascii,{recursive:true});
  fs.writeFileSync(src,[
    "fn main()->int {",
    'let w:map=try_write_text("plain.txt","abc");print(w["ok"]);print(w["error"]==nil);',
    'let r:map=try_read_text("plain.txt");print(r["ok"]);print(r["value"]);',
    'let a:map=try_write_text_atomic("plain.txt","XYZ");print(a["ok"]);',
    'print(file_exists("plain.txt"));return 0; }',""].join("\n"));
  const compile=run(cc,[mode,src,exe],dir);assert.equal(compile.status,0,"ASCII emit "+compile.stderr);
  const out=run(exe,[],ascii);assert.equal(out.status,0,"ASCII run "+out.stderr+" "+out.stdout);
  assert.equal(norm(out.stdout),"true\ntrue\ntrue\nabc\ntrue\ntrue\n");
  assert.equal(fs.readFileSync(path.join(ascii,"plain.txt"),"utf8"),"XYZ");
  assert.deepEqual(fs.readdirSync(ascii),["plain.txt"],"atomic left temporary files");
  assert.equal(sha(cc),hash.cc);assert.equal(sha(gp),hash.gp);assert.equal(sha(zip),hash.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R42-IR79-Unicode-ACP-failclosed-v1",
   policy:"IR79 ASCII-only file paths until WinAPI-W implementation",
   non_ascii_path_cases:results,
   no_mojibake_creation:true,pre_existing_unicode_files_unchanged:true,
   invalid_path_maps_from_try_read_write_atomic_lock:true,
   file_exists_unicode_returns_false:true,direct_read_write_append_fail_exit_2:true,
   ascii_try_file_and_atomic_roundtrip:true,
   full_unicode_path_support:false,legacy_profiles_changed:false,
   compiler_sha256:hash.cc,gp36_sha256:hash.gp,gp36_zip_sha256:hash.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R42_UNICODE_FAIL_CLOSED_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.2] 3 UTF-8 paths x5 fallible operations, 3 direct errors, ASCII/atomic success; no wrong names, GP36 frozen");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});