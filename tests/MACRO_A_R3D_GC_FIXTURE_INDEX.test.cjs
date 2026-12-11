"use strict";const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("R3D GC fixture discovery",()=>{const root=path.resolve(__dirname,"..");for(const folder of ["tests","examples/general_ir"]){for(const f of fs.readdirSync(path.join(root,folder)))if(/gc|memory|heap/i.test(f))console.log(folder+"/"+f);}});
