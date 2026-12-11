"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3D decimal blob generator discovery",()=>{
 for(const dir of ["tests","tools"]){
  const full=path.resolve(__dirname,"..",dir);if(!fs.existsSync(full))continue;
  for(const name of fs.readdirSync(full))
   if(/decimal|formatter|blob/i.test(name))console.log(dir+"/"+name);
 }
});