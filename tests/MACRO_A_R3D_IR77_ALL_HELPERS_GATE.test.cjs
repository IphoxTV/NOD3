"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),compiler=path.join(build,"nod3c_unified.exe");
const frozenGP=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),frozenZip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),
 path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(exe,args,cwd,timeout=14000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout,maxBuffer:1000000});
function pe(pathname){
 const b=fs.readFileSync(pathname),pe=b.readUInt32LE(0x3c),coff=pe+4,opt=coff+20,first=opt+b.readUInt16LE(coff+16),n=b.readUInt16LE(coff+2),sections={};
 for(let i=0;i<n;i++){const at=first+i*40,name=b.toString("ascii",at,at+8).replace(/\0.*$/,"");
  sections[name]={name,rva:b.readUInt32LE(at+12),length:b.readUInt32LE(at+8),offset:b.readUInt32LE(at+20),raw:b.readUInt32LE(at+16)};}
 return {b,sections,flag:b.readUInt16LE(opt+70),pdataSize:b.readUInt32LE(opt+116+3*8),relocSize:b.readUInt32LE(opt+116+5*8)};
}
test("R3E keeps IR77 24-entry regression and accepts the formerly blocked 25th record",()=>{
 assert.ok(vc,"native MSVC harness unavailable");
 const frozen={compiler:sha(compiler),GP36:sha(frozenGP),zip:sha(frozenZip)};
 const work=path.join(build,"macro_a_r3d_ir77_all_helpers");fs.mkdirSync(work,{recursive:true});
 try{
  const srcdir=path.join(work,"src");fs.mkdirSync(srcdir,{recursive:true});
  fs.copyFileSync(path.join(root,"examples","general_ir","ir77_all_helpers.n3"),path.join(srcdir,"all_helpers.n3"));
  fs.cpSync(path.join(root,"examples","general","graphs"),path.join(srcdir,"graphs"),{recursive:true});
  const src=path.join(srcdir,"all_helpers.n3"),old=path.join(work,"old.exe"),next=path.join(work,"ir76.exe");
  for(const [mode,out]of [["--ir43-native-tagged",old],["--ir76-native-aslr-unwind",next]]){
   const r=run(compiler,[mode,src,out],work);
   assert.equal(r.status,0,mode+" compilation: "+r.stdout+"\n"+r.stderr);
  }
  const cases=[[],["alpha"],["alpha","two words"],["","quoted value","backslash path"]];
  for(const [i,args]of cases.entries()){
   const a=run(old,args,work),b=run(next,args,work);
   assert.equal(a.status,args.length,"tagged exe case "+i+" "+a.stdout+"\n"+a.stderr);
   assert.equal(b.status,a.status,"IR76 exe case "+i+" "+b.stdout+"\n"+b.stderr);
   assert.equal(b.stdout.replace(/\r\n/g,"\n"),a.stdout.replace(/\r\n/g,"\n"),"stdout case "+i);
   assert.equal(b.stdout.replace(/\r\n/g,"\n"),"0.3\n","expected decimal output "+i);
  }
  const img=pe(next);
  assert.deepEqual(Object.keys(img.sections),[".text",".data",".reloc",".pdata",".xdata"]);
  assert.equal(img.pdataSize,24*12,"exactly 24 RUNTIME_FUNCTION records");
  assert.equal(img.relocSize,12);
  assert.ok((img.flag&0x160)===0x160);
  assert.equal(img.sections[".xdata"].length,448,"5 generic frames (one GC) + 344 bytes COFF metadata");
  const pd=img.sections[".pdata"],xd=img.sections[".xdata"];
  const kinds={General:0,Graph:0,GC:0,Args:0,Formatter:0},frames=[];
  for(let i=0;i<24;i++){
   const at=pd.offset+12*i,begin=img.b.readUInt32LE(at),end=img.b.readUInt32LE(at+4),rva=img.b.readUInt32LE(at+8);
   assert.ok(begin<end,"empty unwind range "+i);
   assert.ok(i===0||begin>=frames[i-1].end,"unsorted/overlapping pdata at "+i);
   assert.ok(rva>=xd.rva&&rva+4<xd.rva+xd.length,"unwind pointer outside xdata "+i);
   const off=xd.offset+(rva-xd.rva),version=img.b[off],prologue=img.b[off+1],slots=img.b[off+2],reg=img.b[off+3]&15;
   const kind=version===1&&prologue===22&&slots===8&&reg===5?"General":
    version===1&&prologue===16&&slots===7&&reg===13?"Graph":
    version===1&&prologue===15&&slots===9&&reg===5?"GC":
    version===1&&prologue===10&&slots===4&&reg===0?"Args":"Formatter";
   kinds[kind]++;frames.push({begin,end,rva,kind});
  }
  assert.deepEqual(kinds,{General:1,Graph:2,GC:1,Args:1,Formatter:19},"helper metadata counts");
  const probe=path.join(work,"loader_probe.exe"),bat=path.join(work,"loader_probe.cmd");
  const c=path.join(root,"tests","fixtures","ir77_all_helpers_loader_probe.c");
  fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
    'cl /nologo /O2 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /Fe:"'+probe+'" "'+c+'" /link /Brepro',
    "exit /b %errorlevel%"].join("\r\n")+"\r\n");
  const compiled=run("cmd.exe",["/d","/c",bat],root,24000);
  assert.equal(compiled.status,0,"Windows PE loader probe build "+compiled.stdout+"\n"+compiled.stderr);
  const loaded=run(probe,[next],work,13000);
  assert.equal(loaded.status,0,"24 actual Windows unwind lookups + forced rebase "+loaded.stdout+"\n"+loaded.stderr);
  assert.match(loaded.stdout,/IR77 real Windows loader PASS imagebase=.*lookups=24 chains=/);
  const extended=path.join(work,"more.exe"),expanded=path.join(srcdir,"twenty_five.n3");
  const original=fs.readFileSync(src,"utf8");
  fs.writeFileSync(expanded,"fn extra() -> int { return 1; }\n"+original);
  const add=run(compiler,["--ir76-native-aslr-unwind",expanded,extended],work);
  assert.equal(add.status,0,"25th RUNTIME_FUNCTION must now be supported "+add.stdout+"\n"+add.stderr);
  const expandedPE=pe(extended);
  assert.equal(expandedPE.pdataSize,25*12,"25 metadata entries expected");
  const extendedRun=run(extended,["test"],work,12000);
  assert.equal(extendedRun.status,1,"expanded exe failed "+extendedRun.stdout+"\n"+extendedRun.stderr);
  assert.equal(extendedRun.stdout.replace(/\r\n/g,"\n"),"0.3\n");
  const blocked=path.join(work,"blocked.exe"),initial=Buffer.from("NOD3_EXISTING_EXE_DO_NOT_OVERWRITE");
  const invalid=path.join(srcdir,"too_many.n3");
  fs.writeFileSync(invalid,Array.from({length:33},(_,i)=>"fn extra"+i+"()->int {return 1;}").join("\n")+
    "\nfn main()->int { return 0; }\n");
  fs.writeFileSync(blocked,initial);
  const reject=run(compiler,["--ir76-native-aslr-unwind",invalid,blocked],work);
  assert.notEqual(reject.status,0,"frontend 32 function bound must reject 34 functions");
  assert.deepEqual(fs.readFileSync(blocked),initial,"rejected output overwrote old EXE");
  assert.equal(sha(compiler),frozen.compiler);assert.equal(sha(frozenGP),frozen.GP36);assert.equal(sha(frozenZip),frozen.zip);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R3D-IR77-all-helper-24-entry-v1",
   runtime_cases:cases.length,all_runtime_results_equal_IR43:true,decimal_stdout:"0.3\n",
   sections:Object.keys(img.sections),pdata_entries:frames.length,classification:kinds,
   new_25th_record_supported:true,frontend_34_functions_rejected:true,existing_exe_preserved_on_rejection:true,
   native_RtlLookupFunctionEntry_confirmed_24_of_24:true,forced_windows_loader_rebase_in_same_process:true,
   compiler_sha256:frozen.compiler,gp36_sha256:frozen.GP36,gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R3D_IR77_ALL_HELPERS_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] IR77 preserved 24/24 Win64 lookup, 25th metadata now accepted, 34 functions rejected without overwrite");
 }finally{fs.rmSync(work,{recursive:true,force:true,maxRetries:8,retryDelay:160});}
});