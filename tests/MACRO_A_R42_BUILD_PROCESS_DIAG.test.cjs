"use strict";
const {test}=require("node:test"),cp=require("node:child_process");
test("Read process metadata for MSVC build only, no termination",()=>{
 const script="Get-CimInstance Win32_Process -Filter \"name = 'cl.exe'\" | Select-Object ProcessId,ParentProcessId,CreationDate,CommandLine | ConvertTo-Json -Compress";
 const r=cp.spawnSync("powershell.exe",["-NoProfile","-NonInteractive","-Command",script],{encoding:"utf8",windowsHide:true,timeout:10000,maxBuffer:100000});
 console.log("CIM status",r.status,"stdout",(r.stdout||"").slice(0,9000),"stderr",(r.stderr||"").slice(0,1700));
});