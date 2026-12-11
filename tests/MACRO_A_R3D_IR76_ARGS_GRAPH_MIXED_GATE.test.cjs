"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=16000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3D mixed IR76: args helper and graph eval+seek have separate unwind records; actual Windows INT3 in N69",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3d_mixed_args_graph");
 fs.mkdirSync(work,{recursive:true});
 try{
  const corpus=path.join(work,"corpus");fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const src=path.join(corpus,"mixed_args_graph.n3");
  fs.writeFileSync(src,'graph "graphs/parabola.n3" as parabola;\n'+
   'fn calculate() -> int {\n'+
   '  let values:list=args(); let g:map=parabola(2); let opt:map=parabola_seek(0);\n'+
   '  assert(get(g,"y")==16); assert(get(opt,"y")==25);\n'+
   '  return len(values);\n}\n'+
   'fn main()->int { return calculate(); }\n');
  const old=path.join(work,"stable.exe"),exe=path.join(work,"combined.exe");
  for(const [mode,out]of [["--ir43-native-tagged",old],["--ir76-native-aslr-unwind",exe]]){
   const r=run(cc,[mode,src,out],work);
   assert.equal(r.status,0,mode+" build "+r.stdout+"\n"+r.stderr);
  }
  const argsCases=[[],["plain"],["quoted value","slash\\x"],["","a b","ok"]];
  for(const args of argsCases){
   const a=run(old,args,work,10000),b=run(exe,args,work,10000);
   assert.equal(a.status,args.length,"historical result "+a.stdout+"\n"+a.stderr);
   assert.equal(b.status,a.status,"IR76 mixed parity "+b.stdout+"\n"+b.stderr);
   assert.equal(a.stdout.replace(/\r\n/g,"\n"),b.stdout.replace(/\r\n/g,"\n"));
  }
  const image=fs.readFileSync(exe),pe=image.readUInt32LE(0x3c),coff=pe+4,op=coff+20;
  assert.equal(image.readUInt16LE(coff+2),5);
  const n=image.readUInt32LE(op+116+3*8)/12;
  assert.equal(n,5,"two General, eval+seek, args helper");
  const head=op+image.readUInt16LE(coff+16),sh=Array.from({length:5},(_,i)=>{
   const p=head+40*i;return {name:image.toString("ascii",p,p+8).replace(/\0.*$/,""),raw:image.readUInt32LE(p+20),rva:image.readUInt32LE(p+12)};
  });
  assert.deepEqual(sh.map(v=>v.name),[".text",".data",".reloc",".pdata",".xdata"]);
  const parserMeta=[1,10,4,0,10,0x74,2,0,5,0x34,1,0],frames=[];
  for(let i=0;i<n;i++){
   const p=sh[3].raw+12*i,start=image.readUInt32LE(p),end=image.readUInt32LE(p+4),u=image.readUInt32LE(p+8);
   const ui=image.subarray(sh[4].raw+u-sh[4].rva,sh[4].raw+u-sh[4].rva+12);
   assert.ok(start<end,"invalid unwind interval "+i);
   if(i)assert.ok(start>=frames[i-1].end,"overlapping unwound frames");
   frames.push({i,start,end,kind:[...ui].join(",")===parserMeta.join(",")?"N69":((ui[3]&15)===13?"graph":"General")});
  }
  assert.deepEqual(frames.map(v=>v.kind),["General","General","graph","graph","N69"]);
  const probe=path.join(work,"probe.exe"),script=path.join(work,"probe.cmd"),
     c=path.join(root,"tests","fixtures","ir76_n69_mixed_exception_probe.c");
  fs.writeFileSync(script,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
   "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",script],root,23000);
  assert.equal(r.status,0,"native C probe build "+r.stdout+"\n"+r.stderr);
  r=run(probe,[exe],work,10000);
  assert.equal(r.status,0,"N69 actual exception within mixed PE "+r.stdout+"\n"+r.stderr);
  assert.match(r.stdout,/N69 args real unwind PASS 2\/2/);
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR76_ARGS_GRAPH_MIXED_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3D-mixed-N69-graph-IR76-v1",
   runtime_argv_cases:argsCases.length,unwind_function_records:frames,
   real_Win64_INT3_in_N69_with_graph_metadata:true,
   historical_tagged_runtime_parity:true,GP36_unchanged:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] IR76 mixed General + graph eval/seek + args: 5 unwind records, 4 argv cases, 2 real N69 INT3 recovered");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});