"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3D inspect real MSVC COFF formatter .text/.pdata/.xdata",()=>{
 const root=path.resolve(__dirname,".."),obj=path.join(root,"build_general","unified","r2a3_decimal15","decimal15.obj");
 const b=fs.readFileSync(obj),n=b.readUInt16LE(2),off=20+b.readUInt16LE(16),sym=b.readUInt32LE(8),count=b.readUInt32LE(12),str=sym+count*18;
 const nameAt=i=>{const p=sym+i*18;if(b.readUInt32LE(p)===0){let start=str+b.readUInt32LE(p+4),end=start;while(end<b.length&&b[end])end++;return b.toString("utf8",start,end)}return b.toString("ascii",p,p+8).replace(/\0.*$/,"")};
 const symbols=[];for(let i=0;i<count;){const p=sym+i*18;symbols.push({id:i,name:nameAt(i),value:b.readUInt32LE(p+8),section:b.readInt16LE(p+12),type:b.readUInt16LE(p+14),storage:b[p+16],aux:b[p+17]});i+=1+b[p+17]}
 const sections=[];
 for(let i=0;i<n;i++){const p=off+i*40,section={id:i+1,name:b.toString("ascii",p,p+8).replace(/\0.*$/,""),len:b.readUInt32LE(p+16),raw:b.readUInt32LE(p+20),reloc:b.readUInt32LE(p+24),relocs:b.readUInt16LE(p+32),characteristics:b.readUInt32LE(p+36).toString(16)};
  const rel=[];for(let k=0;k<section.relocs;k++){const q=section.reloc+k*10,id=b.readUInt32LE(q+4);rel.push({site:b.readUInt32LE(q),symbol:id,name:nameAt(id),kind:b.readUInt16LE(q+8)})}section.relocations=rel;sections.push(section)}
 console.log("sections",JSON.stringify(sections));console.log("symbols",JSON.stringify(symbols.filter(x=>x.section>0||/n63|mem/.test(x.name)).slice(0,130)));
 for(const s of sections.filter(x=>/pdata|xdata/.test(x.name)))console.log("RAW",s.name,b.subarray(s.raw,s.raw+s.len).toString("hex"));
});