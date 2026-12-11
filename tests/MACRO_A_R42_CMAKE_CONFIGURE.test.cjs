"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),cp=require("node:child_process"),path=require("node:path");
const root=path.resolve(__dirname,".."),
 cmake="C:\\Program Files\\Microsoft Visual Studio\\18\\Community\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe",
 src=path.join(root,"build_general","r42_cmake_source"),
 out=path.join(root,"build_general","r42_cmake_build");
test("R4.2 configure isolated VS18 x64 build for current compiler source",()=>{
 const r=cp.spawnSync(cmake,["-S",src,"-B",out,"-G","Visual Studio 18 2026","-A","x64"],{cwd:root,windowsHide:true,encoding:"utf8",timeout:23000,maxBuffer:1000000});
 console.log("R4.2 CMake configure status",r.status,"stdout",r.stdout?.slice(0,2400),"stderr",r.stderr?.slice(0,1600));
 assert.equal(r.status,0,"CMake VS18 configure failed");
});