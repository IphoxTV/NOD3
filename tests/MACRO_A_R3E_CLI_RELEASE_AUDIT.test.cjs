"use strict";const{test}=require("node:test"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process");
const root=path.resolve(__dirname,"..");const cc=path.join(root,"build_general","unified","nod3c_unified.exe");
test("NOD3 release readiness factual CLI/source audit",()=>{
 const run=args=>cp.spawnSync(cc,args,{cwd:root,encoding:"utf8",windowsHide:true,timeout:5000,maxBuffer:300000});
 const version=run(["--version"]),help=run(["--help"]);
 const files=["package.json","CMakeLists.txt",".github","LICENSE","LICENSE.md","tests/general_regression.py",
  "BUILD_GENERAL_WINDOWS_MSVC.bat","tools/legacy-windows/RUN_GENERAL_LINUX.sh","NOD3_GP36_HEAP_STRINGS_WINDOWS.zip",
  "build_general/unified/nod3c_unified.exe"].map(f=>({file:f,exists:fs.existsSync(path.join(root,f))}));
 const source=fs.readdirSync(path.join(root,"src")).filter(f=>/\.(c|h)$/.test(f));
 const tests=fs.readdirSync(path.join(root,"tests")).filter(f=>/\.test\.(?:cjs|mjs|js)$/.test(f));
 const lines=f=>fs.readFileSync(path.join(root,"src",f),"utf8").split(/\r?\n/).length;
 const totals={sourceFiles:source.length,sourceLOC:source.reduce((x,f)=>x+lines(f),0),
  tests:tests.length};
 console.log(JSON.stringify({version:{exit:version.status,stdout:version.stdout.trim()},
 help:{exit:help.status,contains_native:help.stdout.includes("--ir76-native-aslr-unwind"),
 contains_release_hold:help.stdout.includes("1.0 HOLD"),
 contains_unwind_32_function_note:help.stdout.includes("up to 32 typed functions")},
 files,totals},null,2));
});