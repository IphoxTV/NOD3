"use strict";const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3E maximum functions and unwind section size boundaries",()=>{
 const src=path.resolve(__dirname,"..","src");
 for(const n of fs.readdirSync(src).filter(x=>/\.(h|c)$/.test(x))){
  const lines=fs.readFileSync(path.join(src,n),"utf8").split(/\r?\n/);
  const r=/^\s*#\s*define\s+(N_FUNCS|N3IR31_MAX_FUNCTIONS|N3IR31_MAX_GRAPH|N3IR31_MAX|N3IR43_MAX|N75_)\b/;
  const r2=/n75_begin|n75_end|n75_frame|#define N_FUNCS\b|N3IR31_MAX_FUNCTIONS\b/;
  const hits=lines.map((v,i)=>({v,i:i+1})).filter(o=>r.test(o.v)||(n==="nod3_native_pe64_gp29.c"&&r2.test(o.v))||(n==="nod3_ir31_graph.h"&&r2.test(o.v)));
  if(hits.length)console.log(n,hits.map(h=>h.i+":"+h.v.trim()).slice(0,25).join(" | "));
 }
});