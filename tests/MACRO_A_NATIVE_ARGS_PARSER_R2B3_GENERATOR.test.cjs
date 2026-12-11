"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const source=path.join(root,"src","nod3_ir69_args_parser.c"),testC=path.join(root,"tests","fixtures","n69_args_parser_validation.c");
const run=(exe,args,cwd,t=15000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:500000});
test("N3TIR69 freestanding parser matches MSVC argv and emits local-only x64 code",()=>{
 assert.ok(vc);
 const dir=path.join(build,"macro_a_r2b3_args_parser");fs.mkdirSync(dir,{recursive:true});
 const obj=path.join(dir,"parser.obj"),exe=path.join(dir,"parser_validation.exe"),bat=path.join(dir,"build.cmd");
 fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
  'cl /nologo /c /O2 /GS- /Gy- /GL- /Fo"'+obj+'" "'+source+'"',
  "if errorlevel 1 exit /b 43",
  'cl /nologo /O2 /std:c11 /W4 /D_CRT_SECURE_NO_WARNINGS /Fe:"'+exe+'" "'+testC+'" "'+obj+'" /link /Brepro',
  "exit /b %errorlevel%"].join("\r\n")+"\r\n");
 let r=run("cmd.exe",["/d","/c",bat],root);
 assert.equal(r.status,0,"build "+r.stdout+"\n"+r.stderr);
 const cases=[
  [],["plain"],["a b","c"],['a"b',"back\\slash"],["","x",""],
  ["\\\\server\\share","C:\\path\\",'quoted "test"'],
  ["one","two\tthree",'a\\"b',"trailing\\",""]
 ];
 for(const [i,args]of cases.entries()){
  r=run(exe,args,dir);
  assert.equal(r.status,0,"MSVC argv parity case="+i+" "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/ARGC_MATCH=/);
 }
 const buf=fs.readFileSync(obj),sections=buf.readUInt16LE(2),head=20+buf.readUInt16LE(16);
 const symoff=buf.readUInt32LE(8),nsyms=buf.readUInt32LE(12),strbase=symoff+nsyms*18;
 const symbolName=index=>{
  const p=symoff+index*18;
  if(!buf.readUInt32LE(p)){
   const start=strbase+buf.readUInt32LE(p+4);let end=start;
   while(end<buf.length&&buf[end]!==0)end++;
   return buf.toString("utf8",start,end);
  }
  return buf.toString("ascii",p,p+8).replace(/\x00.*$/,"");
 };
 let code=null,entry=null,fixups=0;
 for(let sec=0;sec<sections;sec++){
  const at=head+sec*40,secNum=sec+1,name=buf.toString("ascii",at,at+8).replace(/\x00.*$/,"");
  if(name!==".text$mn"&&name!==".text")continue;
  code=Buffer.from(buf.subarray(buf.readUInt32LE(at+20),buf.readUInt32LE(at+20)+buf.readUInt32LE(at+16)));
  for(let idx=0;idx<nsyms;){
   const pos=symoff+idx*18;
   if(symbolName(idx)==="n69_next_arg"&&buf.readInt16LE(pos+12)===secNum)
    entry=buf.readUInt32LE(pos+8);
   idx+=1+buf.readUInt8(pos+17);
  }
  const relocAt=buf.readUInt32LE(at+24),relocs=buf.readUInt16LE(at+32);
  for(let j=0;j<relocs;j++){
   const atRel=relocAt+j*10,site=buf.readUInt32LE(atRel),sym=buf.readUInt32LE(atRel+4);
   const sp=symoff+sym*18,kind=buf.readUInt16LE(atRel+8);
   assert.equal(kind,4,"only REL32 internal relocations allowed");
   assert.equal(buf.readInt16LE(sp+12),secNum,"external dependency "+symbolName(sym));
   code.writeInt32LE(buf.readUInt32LE(sp+8)+code.readInt32LE(site)-(site+4),site);fixups++;
  }
 }
 assert.ok(code&&entry!==null&&entry<code.length&&code.length<8192,"parser code/entry invalid");
 const rows=[];for(let i=0;i<code.length;i+=12)rows.push(" "+Array.from(code.subarray(i,i+12),v=>"0x"+v.toString(16).padStart(2,"0")).join(",")+",");
 const content="/* N3TIR69 generated after MSVC argv parity; freestanding KERNEL32-only PE64.\n * Source: nod3_ir69_args_parser.c. Conditional blob used only by args().\n * No external relocations; do not edit binary independently of the source.\n */\n#ifndef NOD3_IR69_ARGS_PARSER_BLOB_H\n#define NOD3_IR69_ARGS_PARSER_BLOB_H\nstatic const unsigned n69_args_parser_offset="+entry+"u;\nstatic const unsigned char n69_args_parser_code[]={\n"+rows.join("\n")+"\n};\n#endif\n";
 const out=path.join(root,"src","nod3_ir69_args_parser_blob.h");fs.writeFileSync(out,content);
 const hash=crypto.createHash("sha256").update(code).digest("hex");
 console.log("[PASS] N3TIR69 args parser "+cases.length+" Windows MSVC argv cases; bytes="+code.length+" entry="+entry+" relocs="+fixups+" SHA256="+hash);
});
