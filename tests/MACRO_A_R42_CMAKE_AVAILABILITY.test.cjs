"use strict";
const {test}=require("node:test"),fs=require("node:fs");
test("R4.2 find existing CMake without installing or touching user environment",()=>{
 const roots=[process.env.ProgramFiles,process.env["ProgramFiles(x86)"]].filter(Boolean);
 const dirs=[];
 for(const root of roots)for(const item of [
  "CMake\\bin\\cmake.exe",
  "Microsoft Visual Studio\\18\\Community\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe",
  "Microsoft Visual Studio\\2022\\BuildTools\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe",
  "Microsoft Visual Studio\\2022\\Community\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe",
  "Microsoft Visual Studio\\18\\BuildTools\\Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe"
 ]){const path=require("node:path").join(root,item);if(fs.existsSync(path))dirs.push(path);}
 console.log("R4.2 CMake candidates",JSON.stringify(dirs));
});