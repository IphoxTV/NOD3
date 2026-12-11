"use strict";const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");test("R3 compiler symbol index",()=>{
 const dir=path.resolve(__dirname,"..","src");
 for(const f of fs.readdirSync(dir)){
  if(!f.endsWith(".h")&&!f.endsWith(".c"))continue;
  const ls=fs.readFileSync(path.join(dir,f),"utf8").split(/\r?\n/);
  const hits=ls.map((line,i)=>({line,i:i+1})).filter(x=>/n3ir37_unified_cli|--ir43-native-tagged|--ir59-native-auto-gc/.test(x.line));
  for(const x of hits)console.log(f+":"+x.i+": "+x.line.slice(0,200));
 }
});