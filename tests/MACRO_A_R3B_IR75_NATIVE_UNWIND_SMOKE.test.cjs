"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const run=(ex,args,cwd,t=26000)=>cp.spawnSync(ex,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("IR75 first real PE .pdata/.xdata generated, runtime and fail-closed unsupported profile",()=>{
 assert.ok(vc);
 const d=path.join(build,"macro_a_r3b_ir75_smoke");fs.mkdirSync(d,{recursive:true});
 try{
  const boot=path.join(d,"boot.cmd");
  fs.writeFileSync(boot,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",'call "'+path.join(root,"tools","legacy-windows","tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat")+'"',"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",boot],root,30000);assert.equal(r.status,0,"boot "+r.stdout+"\n"+r.stderr);
  const src=path.join(d,"main.n3"),exe=path.join(d,"main.exe");
  fs.writeFileSync(src,'fn main()->int { let x: int = 3; let y: int = 7; print("IR75"); return x+y; }\n');
  r=run(cc,["--ir75-native-unwind",src,exe],d);assert.equal(r.status,0,"IR75 emit "+r.stdout+"\n"+r.stderr);
  const b=fs.readFileSync(exe),p=b.readUInt32LE(0x3c),coff=p+4,o=coff+20,sec=o+b.readUInt16LE(coff+16);
  assert.equal(b.readUInt16LE(coff+2),4);
  assert.equal(b.readUInt32LE(o+112+3*8+4),12);
  assert.deepEqual(Array.from({length:4},(_,i)=>b.toString("ascii",sec+i*40,sec+i*40+8).replace(/\0.*$/,"")),[".text",".data",".pdata",".xdata"]);
  const xdata=b.readUInt32LE(sec+3*40+20);
  assert.deepEqual([...b.subarray(xdata,xdata+3)],[1,22,8]);
  r=run(exe,[],d);assert.equal(r.status,10,"IR75 runtime "+r.stdout+"\n"+r.stderr);
  assert.equal(r.stdout.replace(/\r\n/g,"\n"),"IR75\n");
  const blocked=path.join(d,"blocked.exe"),marker=Buffer.from("KEEP");
  fs.writeFileSync(blocked,marker);
  r=run(cc,["--ir75-native-unwind",path.join(root,"examples","general","graph_bridge.n3"),blocked],d);
  assert.notEqual(r.status,0,"IR75 graph must reject");assert.deepEqual(fs.readFileSync(blocked),marker);
  console.log("[PASS] IR75 produces genuine .pdata/.xdata, executes simple single-function app exit10, rejects graph without overwrite");
 }finally{fs.rmSync(d,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});