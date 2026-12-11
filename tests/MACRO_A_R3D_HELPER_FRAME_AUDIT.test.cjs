"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3D GC and formatter frame source inventory",()=>{
 const dir=path.resolve(__dirname,"..","src");
 for(const name of ["nod3_ir45_gc.h","nod3_ir57_gc_index.h","nod3_ir63_decimal15_exact.c","nod3_ir69_args_parser.c"]){
  const f=path.join(dir,name);if(!fs.existsSync(f))continue;
  const lines=fs.readFileSync(f,"utf8").split(/\r?\n/);
  const re=/n57_gc_index_prepare|n57_gc_index_cleanup|n45_emit_gc_machine|n45_|(?:0x5[bdfe])|(?:0x41,0x5[bcdef])|const unsigned char (?:pro|epi|cleanup|tail|epilogue)|static .*n63|__declspec\(noinline\)/;
  const hits=lines.map((line,i)=>({line,i:i+1})).filter(o=>re.test(o.line));
  console.log(name+" ("+lines.length+" lines): "+hits.slice(0,60).map(o=>o.i+":"+o.line.trim().slice(0,155)).join(" | "));
 }
});