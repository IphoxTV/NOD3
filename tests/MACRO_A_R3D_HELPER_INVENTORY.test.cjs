"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3D helper symbol inventory",()=>{
 const dir=path.resolve(__dirname,"..","src");
 const pats=[/n63_decimal15_code/,/n63_decimal15_offset/,/n69_args_parser_code/,/n69_args_parser_offset/,/n45_emit_gc_machine/,/n75_/];
 for(const file of fs.readdirSync(dir).filter(f=>/\.[ch]$/.test(f))){
  const lines=fs.readFileSync(path.join(dir,file),"utf8").split(/\r?\n/);
  const hits=lines.map((line,i)=>({i:i+1,line})).filter(v=>pats.some(p=>p.test(v.line)));
  if(hits.length)console.log(file+": "+hits.slice(0,45).map(v=>v.i+" "+v.line.trim().slice(0,185)).join(" | "));
 }
});