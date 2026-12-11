"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("GC and IO machine-frame inventory",()=>{
 const dir=path.resolve(__dirname,"..","src");
 for(const f of fs.readdirSync(dir).filter(v=>/\.[ch]$/.test(v))){
  const lines=fs.readFileSync(path.join(dir,f),"utf8").split(/\r?\n/);
  for(let i=0;i<lines.length;i++){
   if(/static void n35_io_frame_(enter|leave)|n57_gc_index_release\(|n35_io_frame_enter\(/.test(lines[i]))
    console.log(f+":"+(i+1)+" "+lines.slice(i,i+11).join("\n"));
  }
 }
});