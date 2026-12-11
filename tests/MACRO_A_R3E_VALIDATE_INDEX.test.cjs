"use strict";const{test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("Find N3TIR43 native function cap and C11 General CLI routes",()=>{
 const dir=path.resolve(__dirname,"..","src");
 for(const name of fs.readdirSync(dir).filter(n=>/\.(c|h)$/.test(n))){
  const lines=fs.readFileSync(path.join(dir,name),"utf8").split(/\r?\n/);
  const hits=lines.map((v,i)=>({v,i:i+1})).filter(o=>/native-tagged: 1\.\.16 funcs|n43_validate\(|--ir31|--ir36|--ir37|--ir38|--ir39|N3IR31_MAX_FUNCTIONS|N_FUNCS 32/.test(o.v));
  if(hits.length)console.log(name+": "+hits.slice(0,22).map(x=>x.i+":"+x.v.trim().slice(0,140)).join(" | "));
 }
});