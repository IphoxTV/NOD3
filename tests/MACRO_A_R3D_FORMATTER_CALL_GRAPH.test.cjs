"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("IR77 exact machine-code REL32 call graph audit",()=>{
 const root=path.resolve(__dirname,"..");
 const text=fs.readFileSync(path.join(root,"src","nod3_ir63_decimal15_blob.h"),"utf8");
 const match=/static const unsigned char n63_decimal15_code\[\]=\{([\s\S]*?)\};/.exec(text);
 if(!match)throw Error("no formatter code");
 const bytes=Buffer.from((match[1].match(/0x[0-9a-f]+/ig)||[]).map(x=>parseInt(x,16)));
 const names=new Map([[0,"memset"],[48,"memcpy"],[96,"set"],[192,"mul10"],[272,"shift"],[448,"cmp"],
 [592,"mul64"],[912,"vs_pow10"],[1744,"append"],[1760,"copy_digits"],[1824,"decimal15"]]);
 const calls=[];
 for(let i=0;i+5<bytes.length;i++)if(bytes[i]===0xE8){
  const target=i+5+bytes.readInt32LE(i+1);
  if(target>=0&&target<bytes.length)calls.push({site:i,target,name:names.get(target)||""});
 }
 console.log("CALLS",JSON.stringify(calls.slice(0,125)));
 console.log("targets",JSON.stringify([...new Set(calls.map(c=>c.target))].map(n=>({start:n,name:names.get(n)||""}))));
});