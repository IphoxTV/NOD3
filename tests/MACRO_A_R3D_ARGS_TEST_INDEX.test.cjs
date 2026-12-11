"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3D args test and sample discovery",()=>{
 const root=path.resolve(__dirname,"..");
 for(const rel of ["tests","examples/general_ir","examples/general"]){
  const dir=path.join(root,rel);if(!fs.existsSync(dir))continue;
  const filenames=fs.readdirSync(dir).filter(v=>/\.(n3|test\.cjs)$/.test(v));
  for(const name of filenames){
   if(/arg|parse|cli/.test(name.toLowerCase()))console.log(rel+"/"+name);
  }
 }
});