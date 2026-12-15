"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),cp=require("node:child_process"),path=require("node:path");
const root=path.resolve(__dirname,"..");
test("R4.2 release batch --verify checks only same-compiler receipts",()=>{
 const cmd=path.join(root,"tools","legacy-windows","tools/legacy-windows/RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat");
 const env={...process.env};delete env.NODE_TEST_CONTEXT;
 const r=cp.spawnSync("cmd.exe",["/d","/c",cmd,"--verify"],{cwd:root,env,encoding:"utf8",windowsHide:true,timeout:9000,maxBuffer:1000000});
 assert.equal(r.status,0,r.stdout+"\n"+r.stderr);
 assert.match(r.stdout,/PASS R4\.2, NO-GO 1\.0/);
 console.log("[PASS R4.2] release acceptance batch --verify");
});