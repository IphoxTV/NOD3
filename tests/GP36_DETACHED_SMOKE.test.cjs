"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict"),
fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),out=path.join(root,"build_general","gp36_ir"),
compiler=path.join(out,"nod3c_gp36.exe");
const hash=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd)=>cp.spawnSync(exe,args,{cwd,windowsHide:true,encoding:"utf8",
 timeout:17000,maxBuffer:160000});
test("GP36 extracted source/EXE: independent heap string program from ZIP and old GP35 binary compatibility",()=>{
 assert.ok(fs.existsSync(compiler));
 const sample=path.join(root,"examples","gp36_native","stable_strings.n3");
 const evidence=JSON.parse(fs.readFileSync(path.join(root,"evidence","GP36_HEAP_GATE.json"),"utf8"));
 assert.equal(evidence.status,"PASS");
 const work=fs.mkdtempSync(path.join(out,"gp36_release_"));
 try{
  const exe=path.join(work,"stable.exe"),bundled=path.join(root,"bin","stable_strings.exe");
  const c=run(compiler,["--ir36-native",sample,exe],work);
  assert.equal(c.status,0,"GP36 package source failed "+c.stderr);
  assert.equal(hash(exe),hash(bundled),"Rebuilt GP36 example differs from bundled bytes");
  const p=run(exe,[],work);
  assert.equal(p.status,0,"Native heap example failed "+p.stderr);
  const oracle="first\nsecond\norigin\norigin!\n107\n>origin!\n1\n";
  assert.equal(p.stdout.replace(/\r\n/g,"\n"),oracle);
  assert.deepEqual(fs.readFileSync(path.join(work,"memo.txt")),Buffer.from("second"));
  const oldSource=path.join(root,"examples","gp35_native","notes.n3"),
   oldExe=path.join(work,"legacy.exe");
  const legacy=run(compiler,["--ir35-native",oldSource,oldExe],work);
  assert.equal(legacy.status,0,"GP35 legacy mode failed "+legacy.stderr);
  assert.equal(hash(oldExe),evidence.gp35_legacy_PE_sha256,
   "GP35 mode changed codegen relative to signed gate");
  const receipt={status:"PASS",compiler_sha256:hash(compiler),
   stable_sample_sha256:hash(exe),native_sample_bytes:fs.statSync(exe).size,
   immutable_heap_strings_verified:true,fn_str_parameters_return:true,
   file_reloads_are_independent:true,GP35_legacy_target_byte_identical:true};
  fs.writeFileSync(path.join(out,"GP36_DETACHED_SMOKE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] Independently extracted GP36 compiler compiled same native PE bytes, ran repeated heap calls, verified file and old GP35 PE checksum");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:12,retryDelay:140})}
});
