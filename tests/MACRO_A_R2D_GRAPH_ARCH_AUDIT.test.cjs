"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R2D graph architecture source indexing",()=>{
 const root=path.resolve(__dirname,"..");
 const paths=["src/nod3c.c","src/nod3_general_frontend.h","src/nod3_ir37_control_core.h","src/nod3_ir43_tagged_emit.h","include/nod3_runtime.h"];
 const terms=["static void eval","static bool eval","static int eval","static double eval","seek_sampled","parse_expression","eval_expr","NODE_DERIVED","proof_count","seek_var_count","I41_GRAPH","n46_new_map","n46_map_set","emit_c11_app_stream","N3LiveStudioFrame"];
 for(const f of paths){const lines=fs.readFileSync(path.join(root,f),"utf8").split(/\r?\n/);console.log("FILE",f,lines.length);
  for(const needle of terms){const found=[];for(let i=0;i<lines.length;i++)if(lines[i].includes(needle))found.push(i+1);
   if(found.length)console.log("TERM",needle,JSON.stringify(found.slice(0,28))); }
 }
});