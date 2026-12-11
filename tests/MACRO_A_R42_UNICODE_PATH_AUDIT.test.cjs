"use strict";
/* Empirical Windows filename encoding contract of current direct PE64.
 * Read-only project code, isolated fresh work dirs; classify rather
 * than predeclare Unicode support. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),
 cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),gpzip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(e,args,cwd)=>cp.spawnSync(e,args,{cwd,encoding:"utf8",windowsHide:true,timeout:14000,maxBuffer:1000000});
test("R4.2 characterize native Unicode path behavior and try_* failures on real Windows",()=>{
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(gpzip)},work=path.join(build,"macro_a_r42_unicode_audit");
 fs.mkdirSync(work,{recursive:true});
 try{
  const cases=["simple.txt","café.txt","日本語.txt","emoji_🙂.txt"];
  const results=[];
  for(let i=0;i<cases.length;i++){
   const name=cases[i],wd=path.join(work,"wd"+i),src=path.join(work,"p"+i+".n3"),exe=path.join(work,"p"+i+".exe");
   fs.mkdirSync(wd,{recursive:true});
   const literal=JSON.stringify(name);
   const program='fn main()->int { let w:map=try_write_text('+literal+',"hello");'+
    'print(w["ok"]); print(w["error"]);'+
    'let r:map=try_read_text('+literal+');print(r["ok"]);'+
    'print(r["error"]); print(file_exists('+literal+')); return 0; }\n';
   fs.writeFileSync(src,program,"utf8");
   const c=run(cc,["--ir79-native-auto-gc-aslr-unwind",src,exe],work);
   assert.equal(c.status,0,"compile failed "+name+": "+c.stderr);
   const executed=run(exe,[],wd);
   assert.equal(executed.status,0,"runtime "+name+": "+executed.stderr);
   const entries=fs.readdirSync(wd),output=executed.stdout.replace(/\r\n/g,"\n").trim().split("\n");
   const exact=fs.existsSync(path.join(wd,name));
   results.push({name,unicode:name!=="simple.txt",utf8_bytes:Buffer.byteLength(name),process_exit:executed.status,output,
    actual_filenames:entries,exact_name_created:exact,
    payload_bytes:exact?fs.readFileSync(path.join(wd,name)).toString("utf8"):null});
   if(name==="simple.txt"){assert.equal(exact,true);assert.deepEqual(output,["true","nil","true","nil","true"]);}
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(gpzip),frozen.zip);
  const data={status:"AUDIT_COMPLETE",schema:"NOD3-R42-unicode-ACP-native-audit-v1",
   cases:results,compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip,
   verified_full_unicode_support:results.filter(x=>x.unicode).every(x=>x.exact_name_created&&x.output[0]==="true"),
   windows_codepage_not_forced:true,non_ascii_behavior_is_host_dependent:true};
  fs.writeFileSync(path.join(build,"MACRO_A_R42_UNICODE_PATH_AUDIT.json"),JSON.stringify(data,null,2)+"\n");
  console.log("[R4.2 Unicode path AUDIT] "+JSON.stringify(results.map(x=>({name:x.name,exact:x.exact_name_created,entries:x.actual_filenames,out:x.output}))));
 } finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:150});}
});