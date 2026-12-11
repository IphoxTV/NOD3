"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),cc=path.join(build,"nod3c_unified.exe"),gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),zip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,t=22000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
test("R3D IR76 combined args+GC+graph evaluate/seek: six unwind entries, no xdata alias, real breakpoints in all helpers",()=>{
 assert.ok(vc);
 const frozen={cc:sha(cc),gp:sha(gp),zip:sha(zip)},work=path.join(build,"macro_a_r3d_all_helpers_mixed");
 fs.mkdirSync(work,{recursive:true});
 try{
  const corpus=path.join(work,"corpus");fs.cpSync(path.join(root,"examples","general"),corpus,{recursive:true});
  const src=path.join(corpus,"mixed_all.n3");
  fs.writeFileSync(src,'graph "graphs/parabola.n3" as parabola;\n'+
   'fn worker()->int {\n'+
   '  let argv:list=args(); let g:map=parabola(2); let opt:map=parabola_seek(0);\n'+
   '  let t:list=list("a"+"b"); let free_count:num=gc();\n'+
   '  assert(free_count>=0); assert(get(g,"y")==16); assert(get(opt,"y")==25);\n'+
   '  assert(t[0]=="ab"); return len(argv);\n}\n'+
   'fn main()->int { return worker(); }\n');
  const legacy=path.join(work,"tagged.exe"),native=path.join(work,"unwind.exe");
  for(const [mode,exe]of [["--ir43-native-tagged",legacy],["--ir76-native-aslr-unwind",native]]){
   const r=run(cc,[mode,src,exe],work);
   assert.equal(r.status,0,"compile "+mode+" "+r.stdout+"\n"+r.stderr);
  }
  for(const args of [[],["one"],["a b","two"],["","a","b"]]){
   const a=run(legacy,args,work,14000),b=run(native,args,work,14000);
   assert.equal(a.status,args.length,"legacy program "+a.stdout+"\n"+a.stderr+" signal "+a.signal);
   assert.equal(b.status,a.status,"IR76 combined program "+b.stdout+"\n"+b.stderr+" signal "+b.signal);
   assert.equal(b.stdout.replace(/\r\n/g,"\n"),a.stdout.replace(/\r\n/g,"\n"));
  }
  const b=fs.readFileSync(native),pe=b.readUInt32LE(0x3c),coff=pe+4,op=coff+20,sec=op+b.readUInt16LE(coff+16);
  const names=Array.from({length:5},(_,i)=>b.toString("ascii",sec+i*40,sec+i*40+8).replace(/\0.*$/,""));
  assert.deepEqual(names,[".text",".data",".reloc",".pdata",".xdata"]);
  const pdata=sec+3*40,xdata=sec+4*40;
  const pdataAt=b.readUInt32LE(pdata+20),xdataAt=b.readUInt32LE(xdata+20),xdataRva=b.readUInt32LE(xdata+12),xsize=b.readUInt32LE(xdata+8);
  assert.equal(b.readUInt32LE(op+116+3*8),72,"2 General + 2 graph + 1 GC + 1 args");
  assert.equal(xsize,124,"6*20 + 4 extra for 24-byte GC metadata");
  const frames=[];
  for(let i=0;i<6;i++){
   const p=pdataAt+i*12,begin=b.readUInt32LE(p),end=b.readUInt32LE(p+4),rva=b.readUInt32LE(p+8),at=xdataAt+rva-xdataRva;
   assert.ok(begin<end);
   const ui=b.subarray(at,at+4);
   const kind=ui[1]===15&&ui[2]===9&&ui[3]===5?"GC":
    (ui[1]===10&&ui[2]===4&&ui[3]===0?"N69":
     ((ui[3]&15)===13?"graph":"General"));
   frames.push({kind,begin,end,unwind_rva:rva});
   if(i)assert.ok(begin>=frames[i-1].end,"overlapping code frames");
  }
  assert.deepEqual(frames.map(f=>f.kind),["General","General","graph","graph","GC","N69"]);
  assert.equal(frames[5].unwind_rva-frames[4].unwind_rva,24,"GC metadata must shift the following args unwind by four bytes");
  const probes=[
   {id:"args",source:"ir76_n69_mixed_exception_probe.c",pattern:/N69 args real unwind PASS 2\/2/},
   {id:"gc",source:"ir76_gc_real_exception_probe.c",pattern:/GC real Win64 unwind PASS 2\/2/},
   {id:"graph",source:"ir75_graph_live_operand_probe.c",pattern:/graph-real-unwind PASS thunks=2 mode=live-RPN-operand/}
  ];
  const script=path.join(work,"probes.cmd");
  fs.writeFileSync(script,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
   ...probes.flatMap((p,i)=>[
    'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+path.join(work,p.id+".exe")+'" "'+path.join(root,"tests","fixtures",p.source)+'" /link /Brepro',
    "if errorlevel 1 exit /b "+(44+i)]),"exit /b %errorlevel%"].join("\r\n")+"\r\n");
  let r=run("cmd.exe",["/d","/c",script],root,29000);
  assert.equal(r.status,0,"probe compilation "+r.stdout+"\n"+r.stderr);
  for(const p of probes){
   const command=p.id==="graph"?[native,"--deep"]:[native];
   r=run(path.join(work,p.id+".exe"),command,work,15000);
   assert.equal(r.status,0,p.id+" real breakpoint unwind "+r.stdout+"\n"+r.stderr+" signal "+r.signal);
   assert.match(r.stdout,p.pattern);
  }
  assert.equal(sha(cc),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(zip),frozen.zip);
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR76_ARGS_GRAPH_GC_MIXED_GATE.json"),JSON.stringify({
   status:"PASS_RESTRICTED",schema:"NOD3-R3D-mixed-three-helper-types-v1",
   runtime_arg_cases:4,unwind_frames:frames,extra_GC_unwind_slots_correct:true,
   actual_WIN64_breakpoint_helper_probes:["args","GC","graph evaluate+seek"],
   historical_runtime_equivalent:true,formatter_helper_still_unqualified:true,
   compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,zip_sha256:frozen.zip
  },null,2)+"\n");
  console.log("[PASS] R3D IR76: args+GC+graph (6 metadata entries), Windows INT3 across all 3 helper kinds, runtime parity");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:180});}
});