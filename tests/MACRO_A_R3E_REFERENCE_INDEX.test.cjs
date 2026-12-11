"use strict";const{test}=require("node:test"),fs=require("node:fs"),path=require("node:path");
test("C11 General runtime build workflow",()=>{for(const name of fs.readdirSync(__dirname).filter(n=>/GENERAL.*RUNTIME_GATE|DUAL.*C11/.test(n))){
 const f=fs.readFileSync(path.join(__dirname,name),"utf8"),lines=f.split(/\r?\n/);
 const matches=lines.map((v,i)=>({v,i:i+1})).filter(x=>/--general-ir|cl \/nologo|cl\.exe|\/Fe:|C11|clang/.test(x.v));
 console.log(name,matches.slice(0,18).map(x=>x.i+" "+x.v.trim().slice(0,185)).join(" | "));
 }});