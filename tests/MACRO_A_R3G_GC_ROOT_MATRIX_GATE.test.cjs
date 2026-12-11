"use strict";
/* R3.G targeted regression: live aliases through record->map->list,
 * nested recursion and repeatedly-created dead containers. */
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),
 path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
const expected="prefix-survived\nroot\nsurvived\ntrue\ntrue\n",norm=s=>s.replace(/\r\n/g,"\n");
function program(depth,iterations){return [
"type Vault { items:list; lookup:map; }",
"fn churn(depth:int, root:Vault, iterations:int) -> str {",
" if(depth==0) {",
"  var i:int=0;",
"  while(i<iterations) {",
"   { let dead:list=list(i,\"discard\"); let tmp:map=map(); set(tmp,\"key\",dead); }",
"   i=i+1;",
"  }",
"  return root.lookup[\"saved\"][1];",
" }",
" return churn(depth-1,root,iterations);",
"}",
"fn main()->int {",
" let items:list=list(\"root\",\"survived\");",
" let lookup:map=map(); set(lookup,\"saved\",items);",
" let vault:Vault=Vault(items,lookup);",
" let label:str=\"prefix-\"+churn("+depth+",vault,"+iterations+");",
" print(label);print(vault.items[0]);",
" print(vault.lookup[\"saved\"][1]);",
" print(vault.lookup[\"saved\"]==vault.items);",
" print(memory_used()<8000000);",
" return 0;",
"}",""
].join("\n");}
test("R3.G randomized bounded root matrix: recursive live aliases and dead list/map churn",()=>{
 assert.ok(vc,"MSVC needed for independent C11 oracles");
 const hash={cc:sha(cc),gp:sha(gp),zip:sha(zip)};
 const dir=path.join(build,"macro_a_r3g_roots");fs.mkdirSync(dir,{recursive:true});
 try{
  const scenarios=[{depth:3,iterations:8000},{depth:8,iterations:26000},{depth:16,iterations:64000}];
  const results=[];
  for(const [i,item] of scenarios.entries()){
   const src=path.join(dir,"case"+i+".n3"),exe=path.join(dir,"auto"+i+".exe");
   fs.writeFileSync(src,program(item.depth,item.iterations));
   const comp=run(cc,["--ir59-native-auto-gc",src,exe],dir);
   assert.equal(comp.status,0,"auto compile "+i+" "+comp.stderr);
   const exec=run(exe,[],dir,18000);
   assert.equal(exec.status,0,"auto execution "+i+" "+exec.stdout+" "+exec.stderr);
   assert.equal(norm(exec.stdout),expected,"auto preserved references "+i);
   results.push({...item,source_sha256:sha(src),auto_exit:exec.status,auto_output_ok:true});
  }
  const src=path.join(dir,"case0.n3"),old=path.join(dir,"manual.exe");
  let r=run(cc,["--ir43-native-tagged",src,old],dir);
  assert.equal(r.status,0,"manual small compile "+r.stderr);
  r=run(old,[],dir);
  assert.equal(r.status,0,"manual small run "+r.stderr);
  assert.ok([expected,expected.replace(/\ntrue\n$/,"\nfalse\n")].includes(norm(r.stdout)),"manual functional output (memory not required to match)");
  const clCommands=["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42"];
  for(const mode of ["--general-ir","--general-legacy"]){
   const name=mode==="--general-ir"?"ir":"legacy";
   const c=path.join(dir,name+".c"),exe=path.join(dir,name+".exe");
   r=run(cc,[mode,src,c],dir);assert.equal(r.status,0,"C11 "+mode+" generate "+r.stderr);
   clCommands.push('cl /nologo /O2 /std:c11 /W4 /WX /wd4456 /wd4505 /wd4702 /D_CRT_SECURE_NO_WARNINGS /I"'+path.join(root,"include")+'" /Fe:"'+exe+'" "'+c+'" /link /Brepro');
   clCommands.push("if errorlevel 1 exit /b 43");
  }
  clCommands.push("exit /b 0");
  const bat=path.join(dir,"oracles.cmd");fs.writeFileSync(bat,clCommands.join("\r\n")+"\r\n");
  r=run("cmd.exe",["/d","/c",bat],dir,25000);assert.equal(r.status,0,"C11 compile "+r.stdout+" "+r.stderr);
  for(const name of ["ir","legacy"]){
   const exe=path.join(dir,name+".exe");
   const result=run(exe,[],dir);
   assert.equal(result.status,0,name+" C11 exit "+result.stderr);
   assert.ok([expected,expected.replace(/\ntrue\n$/,"\nfalse\n")].includes(norm(result.stdout)),name+" semantic parity (memory differs by collector)");
  }
  assert.equal(sha(cc),hash.cc);assert.equal(sha(gp),hash.gp);assert.equal(sha(zip),hash.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3G-nested-live-root-matrix-v1",
   scenarios,results,live_record_map_list_alias:true,nested_recursive_roots:true,
   small_IR43_and_two_C11_parity:true,verified_auto_gc_default:false,
   verified_combined_ASLR_unwind_auto_gc:false,verified_all_safepoint_paths:false,
   compiler_sha256:hash.cc,gp36_sha256:hash.gp,gp36_zip_sha256:hash.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3G_GC_ROOT_MATRIX_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS R3.G] 3 recursive live-root auto-GC scenarios; manual IR43 + two C11 small oracles; GP36 unchanged");
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:170});}
});