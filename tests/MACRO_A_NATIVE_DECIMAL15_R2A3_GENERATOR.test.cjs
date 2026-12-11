"use strict";
/* R2.A3 development-only assembler/harness.
 * Generates a reloc-free native x64 blob solely after C11 formatter parity.
 */
const {test}=require("node:test"),assert=require("node:assert/strict");
const fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,"..");
const source=path.join(root,"src","nod3_ir63_decimal15_exact.c");
const dir=path.join(root,"build_general","unified","r2a3_decimal15");
const vc=[String.raw`C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat`,
String.raw`C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat`].find(fs.existsSync);
test("R2.A3 decimal15 freestanding x64 formatter vs C11 %.15g",()=>{
 assert.ok(vc,"MSVC missing");
 fs.mkdirSync(dir,{recursive:true});
 const obj=path.join(dir,"decimal15.obj"),testObj=path.join(dir,"decimal15_test.obj"),exe=path.join(dir,"decimal15_validation.exe");
 const c=path.join(root,"tests","fixtures","n63_decimal15_validation.c"),bat=path.join(dir,"compile.cmd");
 fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
  'cl /nologo /c /O2 /GS- /Gy- /GL- /DN63_EMBED /D_CRT_SECURE_NO_WARNINGS /Fo"'+obj+'" "'+source+'"',
  "if errorlevel 1 exit /b 43",
  'cl /nologo /c /O2 /GS- /Gy- /GL- /D_CRT_SECURE_NO_WARNINGS /Fo"'+testObj+'" "'+source+'"',
  "if errorlevel 1 exit /b 43",
  'cl /nologo /O2 /std:c11 /W4 /D_CRT_SECURE_NO_WARNINGS /Fe:"'+exe+'" "'+c+'" "'+testObj+'" /link /Brepro',
  "exit /b %errorlevel%"].join("\r\n")+"\r\n");
 const run=(ex,args,timeout=30000)=>cp.spawnSync(ex,args,{cwd:dir,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
 let r=run("cmd.exe",["/d","/c",bat]);
 assert.equal(r.status,0,"assemble/build failed:\n"+r.stdout+"\n"+r.stderr);
 r=run(exe,[],18000);
 assert.equal(r.status,0,"decimal formatting mismatch:\n"+r.stdout+"\n"+r.stderr);
 const buf=fs.readFileSync(obj);
 const sections=buf.readUInt16LE(2),header=20+buf.readUInt16LE(16);
 const symoff=buf.readUInt32LE(8),nsyms=buf.readUInt32LE(12);
 const strbase=symoff+nsyms*18;
 const symbolName=index=>{
  const s=symoff+index*18;
  if(buf.readUInt32LE(s)===0){
   const offset=buf.readUInt32LE(s+4);
   let end=strbase+offset;
   while(end<buf.length&&buf[end]!==0)end++;
   return buf.toString("utf8",strbase+offset,end);
  }
  return buf.toString("ascii",s,s+8).replace(/\x00.*$/,"");
 };
 let code=null,entry=null,internalRelocs=0;
 for(let i=0;i<sections;i++){
  const at=header+i*40,secNum=i+1;
  const name=buf.toString("ascii",at,at+8).replace(/\x00.*$/,"");
  if(name!==".text$mn"&&name!==".text")continue;
  const size=buf.readUInt32LE(at+16),offset=buf.readUInt32LE(at+20);
  code=Buffer.from(buf.subarray(offset,offset+size));
  const local={};
  for(let idx=0;idx<nsyms;){
   const sp=symoff+idx*18,sec=buf.readInt16LE(sp+12);
   if(sec===secNum)local[symbolName(idx)]=buf.readUInt32LE(sp+8);
   idx+=1+buf.readUInt8(sp+17);
  }
  if(local.n63_decimal15_exact!==undefined)entry=local.n63_decimal15_exact;
  const reloff=buf.readUInt32LE(at+24),relocs=buf.readUInt16LE(at+32);
  for(let k=0;k<relocs;k++){
   const re=reloff+k*10,site=buf.readUInt32LE(re);
   const si=buf.readUInt32LE(re+4),sp=symoff+si*18;
   const kind=buf.readUInt16LE(re+8),sec=buf.readInt16LE(sp+12);
   assert.equal(kind,4,"Only IMAGE_REL_AMD64_REL32 allowed");
   const requested=symbolName(si);
   const replacement=requested==="memset"?"n63_local_memset":requested==="memcpy"?"n63_local_memcpy":null;
   const target=sec===secNum?buf.readUInt32LE(sp+8):
      (replacement?local[replacement]:undefined);
   assert.ok(target!==undefined,"External symbol forbidden: "+requested);
   const addend=code.readInt32LE(site);
   const disp=target+addend-(site+4);
   assert.ok(disp>=-2147483648&&disp<=2147483647,"rel32 overflow");
   code.writeInt32LE(disp,site);
   internalRelocs++;
  }
 }
 assert.ok(code&&code.length<16000&&entry!==null&&entry<code.length,"missing/big .text formatter or entry point");
 console.log("EXACT_COFF_VERIFIED bytes="+code.length+" local_relocations="+internalRelocs+" entry="+entry);
 const out=path.join(root,"src","nod3_ir63_decimal15_blob.h");
 const items=Array.from(code,v=>"0x"+v.toString(16).padStart(2,"0"));
 const rows=[];for(let i=0;i<items.length;i+=12)rows.push(" "+items.slice(i,i+12).join(",")+",");
 const textData="/* Generated from nod3_ir63_decimal15_exact.c after 20k parity checks.\n * Dev-only MSVC -> reloc-free COFF .text; emitted PE64 has NO C dependency.\n * DO NOT edit bytes independently of the audited exact-C reference.\n */\n#ifndef NOD3_IR63_DECIMAL15_BLOB_H\n#define NOD3_IR63_DECIMAL15_BLOB_H\nstatic const unsigned n63_decimal15_offset="+entry+"u;\nstatic const unsigned char n63_decimal15_code[]={\n"+rows.join("\n")+"\n};\n#endif\n";
 fs.writeFileSync(out,textData);
 const sum=crypto.createHash("sha256").update(code).digest("hex");
 console.log("[PASS] R2.A3 20k IEEE754 samples match %.15g, exact-integer x64 blob bytes="+code.length+" sha256="+sum);
});
