"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict"),
fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","gp36_ir");
const vc=["C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\VC\\Auxiliary\\Build\\vcvars64.bat",
"C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Auxiliary\\Build\\vcvars64.bat"].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=18000)=>cp.spawnSync(exe,args,{cwd,windowsHide:true,
 encoding:"utf8",timeout:t,maxBuffer:180000});
test("GP36 single release stage: deterministic SHA zip, fresh extracted MSVC compiler build byte identical",()=>{
 assert.ok(vc);fs.mkdirSync(build,{recursive:true});
 const pack=()=>{
  const r=run("py",["-3","tests/gp36_package.py"],root);
  assert.equal(r.status,0,r.stdout+"\n"+r.stderr);
  return JSON.parse(fs.readFileSync(path.join(build,"GP36_PACKAGE.json"),"utf8"));
 };
 const first=pack(),second=pack();
 assert.equal(first.sha256,second.sha256,"ZIP was not deterministic");
 assert.equal(sha(path.join(root,second.zip)),second.sha256);
 assert.equal(sha(path.join(build,"nod3c_gp36.exe")),second.compiler_sha256);
 const stage=path.join(build,"gp36_isolated"),marker=path.join(stage,".gp36_owned");
 if(fs.existsSync(stage)){
  assert.equal(fs.readFileSync(marker,"utf8"),"GP36-OWNED-STAGE\n");
  fs.rmSync(stage,{recursive:true,force:true,maxRetries:12,retryDelay:140});
 }
 fs.mkdirSync(stage,{recursive:true});fs.writeFileSync(marker,"GP36-OWNED-STAGE\n");
 const verify=[
  "import sys,zipfile,hashlib",
  "z=zipfile.ZipFile(sys.argv[1]);assert z.testzip() is None",
  "prefix='NOD3_GP36_CURRENT/'",
  "lines=z.read(prefix+'SHA256SUMS.txt').decode('ascii').splitlines()",
  "assert len(lines)==len(z.namelist())-1",
  "for line in lines:",
  " h,n=line.split('  ',1)",
  " assert hashlib.sha256(z.read(prefix+n)).hexdigest()==h,n",
  "z.extractall(sys.argv[2])",
  "print('verified all SHA256 entries')"
 ].join("\n");
 const unpack=run("py",["-3","-c",verify,path.join(root,second.zip),stage],root);
 assert.equal(unpack.status,0,unpack.stdout+"\n"+unpack.stderr);
 const extracted=path.join(stage,"NOD3_GP36_CURRENT");
 for(const obsolete of ["gp35_ir","gp34_ir","gp33_ir"])
  assert.ok(!fs.existsSync(path.join(extracted,"build_general",obsolete)));
 assert.equal(sha(path.join(extracted,"bin","nod3c_gp36.exe")),second.compiler_sha256);
 const boot=path.join(stage,"rebuild.cmd");
 fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 10",
  'call "'+path.join(extracted,"tools/legacy-windows/BUILD_GP36_WINDOWS.bat")+'"',
  "exit /b %errorlevel%"].join("\r\n")+"\r\n");
 const compiled=run("cmd.exe",["/d","/c",boot],extracted,35000);
 assert.equal(compiled.status,0,compiled.stdout+"\n"+compiled.stderr);
 const fresh=path.join(extracted,"build_general","gp36_ir","nod3c_gp36.exe");
 assert.equal(sha(fresh),second.compiler_sha256,"GP36 compiler rebuilt differently from ZIP");
 assert.ok(fs.existsSync(path.join(extracted,"tests","GP36_DETACHED_SMOKE.test.cjs")));
 const report={status:"STAGED",stage,detached_root:extracted,
  package_sha256:second.sha256,package_bytes:second.bytes,entries:second.entries,
  compiler_sha256:second.compiler_sha256,all_SHA256_verified:true,
  compiler_rebuilt_byte_identical:true,detached_test_pending:true};
 fs.writeFileSync(path.join(build,"GP36_RELEASE_STAGE.json"),JSON.stringify(report,null,2)+"\n");
 const stale=path.join(build,"GP36_RELEASE_PASS.json");
 if(fs.existsSync(stale))fs.rmSync(stale);
 console.log("[PASS] GP36 deterministic ZIP "+second.bytes+" bytes "+second.entries+
  " entries; compiler rebuilt from extracted source byte-identical; direct independent test pending");
 console.log("[ZIP] "+second.zip+" sha256 "+second.sha256);
});
