"use strict";
/* R4.2 native IR79 file contract: filenames are restricted to ASCII
 * while UTF-8 FILE CONTENTS remain byte-preserving; 32KiB file reads
 * are intentionally bounded and >32768 returns too_large. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:12000,maxBuffer:1000000});
const mode="--ir79-native-auto-gc-aslr-unwind";
const norm=s=>s.replace(/\r\n/g,"\n");
test("IR79 file contents can be UTF-8; exact 32768, too_large 32769 and embedded NUL are fail-closed",()=>{
 const b={cc:sha(cc),gp:sha(gp),zip:sha(zip)},wd=path.join(build,"macro_a_r42_file_cap");
 fs.mkdirSync(wd,{recursive:true});
 try{
  const cases=[
   {name:"utf8_contents",src:'let w:map=try_write_text_atomic("safe.txt","Caffè 🙂"); print(w["ok"]); let r:map=try_read_text("safe.txt"); print(r["ok"]); print(r["value"]);',expected:"true\ntrue\nCaffè 🙂\n",check:()=>assert.equal(fs.readFileSync(path.join(wd,"safe.txt"),"utf8"),"Caffè 🙂")},
   {name:"exact_limit",src:'let r:map=try_read_text("exact.txt");print(r["ok"]);print(len(r["value"]));print(r["error"]==nil);',expected:"true\n32768\ntrue\n",setup:()=>fs.writeFileSync(path.join(wd,"exact.txt"),Buffer.alloc(32768,97))},
   {name:"overlimit",src:'let r:map=try_read_text("oversize.txt");print(r["ok"]);print(r["error"]);print(r["value"]==nil);',expected:"false\ntoo_large\ntrue\n",setup:()=>fs.writeFileSync(path.join(wd,"oversize.txt"),Buffer.alloc(32769,98))},
   {name:"binary",src:'let r:map=try_read_text("binary.txt");print(r["ok"]);print(r["error"]);print(r["value"]==nil);',expected:"false\nbinary_unsupported\ntrue\n",setup:()=>fs.writeFileSync(path.join(wd,"binary.txt"),Buffer.from([65,0,66]))}
  ];
  for(const c of cases){
   if(c.setup)c.setup();
   const file=path.join(wd,c.name+".n3"),exe=path.join(wd,c.name+".exe");
   fs.writeFileSync(file,"fn main()->int { "+c.src+" return 0; }\n","utf8");
   let rr=run(cc,[mode,file,exe],wd);assert.equal(rr.status,0,"compile "+c.name+" "+rr.stderr);
   rr=run(exe,[],wd);assert.equal(rr.status,0,"runtime "+c.name+" "+rr.stderr+" "+rr.stdout);
   assert.equal(norm(rr.stdout),c.expected,c.name+" output");
   if(c.check)c.check();
  }
  assert.equal(sha(cc),b.cc);assert.equal(sha(gp),b.gp);assert.equal(sha(zip),b.zip);
  const receipt={schema:"NOD3-R42-IR79-file-size-and-UTF8-content-v1",status:"PASS_RESTRICTED",
   utf8_text_content_atomic_file_roundtrip:true,ascii_filenames_only:true,
   exact_native_text_read_bytes:32768,oversize_native_text_bytes:32769,
   errors_checked:["too_large","binary_unsupported"],no_truncation:true,
   compiler_sha256:b.cc,gp36_sha256:b.gp,gp36_zip_sha256:b.zip,
   large_file_over_32KiB_support:false};
  fs.writeFileSync(path.join(build,"MACRO_A_R42_FILE_CAP_CONTRACT_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R4.2] valid UTF-8 file contents + exact 32KiB; >32KiB and NUL correctly rejected in IR79");
 } finally{fs.rmSync(wd,{recursive:true,force:true,maxRetries:6,retryDelay:100});}
});