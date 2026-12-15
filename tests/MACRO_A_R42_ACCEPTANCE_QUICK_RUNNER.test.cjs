"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),cp=require("node:child_process"),path=require("node:path");
const root=path.resolve(__dirname,"..");
test("R4.2 Windows --quick replays Unicode/legacy/corpus/package gates then checks receipts",()=>{
 const cmd=path.join(root,"tools","legacy-windows","tools/legacy-windows/RUN_NOD3_PREVIEW_ACCEPTANCE_WINDOWS.bat");
 const env={...process.env};delete env.NODE_TEST_CONTEXT;
 const r=cp.spawnSync("cmd.exe",["/d","/c",cmd,"--quick"],{cwd:root,env,encoding:"utf8",windowsHide:true,timeout:38000,maxBuffer:2000000});
 assert.equal(r.status,0,(r.stdout||"")+"\n"+(r.stderr||"")+"\n"+r.error);
 const output=r.stdout||"";
 for(const marker of ["MACRO_A_R42_UNICODE_FAIL_CLOSED_GATE","MACRO_A_R42_FILE_CAP_CONTRACT_GATE","MACRO_A_R42_LEGACY_PE_PARITY_GATE","MACRO_A_R2D_NATIVE_GENERAL_10_RUNTIME_GATE","MACRO_A_R42_PREVIEW_PACKAGE_GATE","PASS R4.2, NO-GO 1.0","PASS quick smoke"])
  assert.ok(output.includes(marker),"missing replay/check: "+marker);
 assert.match(output,/ℹ fail 0/);
 console.log("[PASS R4.2] Windows batch --quick reran Unicode, IR43, General10, ZIP then 14 same-compiler receipts");
});