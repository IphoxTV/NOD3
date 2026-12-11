"use strict";const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R2D native PE code-capacity boundary source audit",()=>{
 const s=fs.readFileSync(path.resolve(__dirname,"..","src","nod3_native_pe64_gp29.c"),"utf8").split(/\r?\n/);
 for(let i=0;i<s.length;i++)if(/N_CODE|rawcode|code buffer full|code_rva|section|4096|65536/.test(s[i]))
  console.log((i+1)+": "+s[i].slice(0,180));
});