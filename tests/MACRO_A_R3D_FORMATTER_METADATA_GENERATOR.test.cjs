"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),src=path.join(root,"src","nod3_ir63_decimal15_exact.c");
const blob=path.join(root,"src","nod3_ir63_decimal15_blob.h"),out=path.join(root,"src","nod3_ir77_decimal15_unwind.h");
const vc=[path.join(process.env.ProgramFiles||"","Microsoft Visual Studio","18","Community","VC","Auxiliary","Build","vcvars64.bat"),path.join(process.env["ProgramFiles(x86)"]||"","Microsoft Visual Studio","2022","BuildTools","VC","Auxiliary","Build","vcvars64.bat")].find(fs.existsSync);
const hash=b=>crypto.createHash("sha256").update(b).digest("hex");
const run=(exe,args,cwd,t=27000)=>cp.spawnSync(exe,args,{cwd,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function dump(name,bytes){const rows=[];for(let k=0;k<bytes.length;k+=12)rows.push(" "+[...bytes.subarray(k,k+12)].map(x=>"0x"+x.toString(16).padStart(2,"0")).join(",")+",");return "static const unsigned char "+name+"[]={\n"+rows.join("\n")+"\n};\n";}
test("R3D formatter COFF machine/unwind metadata audited; regenerate independent immutable C header",()=>{
 assert.ok(vc);
 const dir=path.join(root,"build_general","unified","macro_a_r3d_n77_metadata");
 fs.mkdirSync(dir,{recursive:true});
 const obj=path.join(dir,"formatter.obj"),bat=path.join(dir,"build.cmd");
 fs.writeFileSync(bat,["@echo off",'call "'+vc+'" >NUL',"if errorlevel 1 exit /b 42",
  'cl /nologo /c /O2 /GS- /Gy- /GL- /DN63_EMBED /D_CRT_SECURE_NO_WARNINGS /Fo"'+obj+'" "'+src+'"',
  "exit /b %errorlevel%"].join("\r\n")+"\r\n");
 const built=run("cmd.exe",["/d","/c",bat],root,24000);
 assert.equal(built.status,0,"MSVC COFF build "+built.stdout+"\n"+built.stderr);
 const b=fs.readFileSync(obj),sectionCount=b.readUInt16LE(2),sh=20+b.readUInt16LE(16),sym=b.readUInt32LE(8),symCount=b.readUInt32LE(12),str=sym+symCount*18;
 const symbolIndex={};
 const nameOf=id=>{const p=sym+id*18;if(b.readUInt32LE(p)===0){const begin=str+b.readUInt32LE(p+4);let end=begin;while(end<b.length&&b[end])end++;return b.toString("utf8",begin,end)}return b.toString("ascii",p,p+8).replace(/\0.*$/,"")};
 const symbols=[];
 for(let id=0;id<symCount;){const p=sym+id*18;const v={id,name:nameOf(id),value:b.readUInt32LE(p+8),section:b.readInt16LE(p+12),aux:b[p+17]};symbols[id]=v;symbolIndex[v.name]=v;id+=1+v.aux}
 const sections=[];
 for(let i=0;i<sectionCount;i++){const p=sh+i*40;sections.push({id:i+1,name:b.toString("ascii",p,p+8).replace(/\0.*$/,""),
  raw:b.readUInt32LE(p+20),size:b.readUInt32LE(p+16),relocs:b.readUInt16LE(p+32),reloc:b.readUInt32LE(p+24)})}
 const textSection=sections.find(x=>x.name===".text$mn"),pd=sections.find(x=>x.name===".pdata"),xd=sections.find(x=>x.name===".xdata");
 assert.ok(textSection&&pd&&xd);
 assert.equal(pd.size,228,"MSVC formatter .pdata changed: audit required");
 assert.equal(xd.size,344,"MSVC formatter .xdata changed: audit required");
 assert.equal(pd.relocs,57);assert.equal(xd.relocs,42);
 const textCode=Buffer.from(b.subarray(textSection.raw,textSection.raw+textSection.size));
 function relocs(section){
  const items=[];
  for(let k=0;k<section.relocs;k++){
   const p=section.reloc+10*k,where=b.readUInt32LE(p),id=b.readUInt32LE(p+4),kind=b.readUInt16LE(p+8);
   const symb=symbols[id];assert.ok(symb,"symbol not found "+id);
   if(section===textSection){
    assert.equal(kind,4,"unexpected code relocation");
    const target=symb.section===textSection.id?symb.value:
      symb.name==="memset"?symbolIndex.n63_local_memset.value:
      symb.name==="memcpy"?symbolIndex.n63_local_memcpy.value:null;
    assert.notEqual(target,null,"foreign code relocation "+symb.name);
    const addend=textCode.readInt32LE(where);
    textCode.writeInt32LE(target+addend-(where+4),where);
   }else{
    assert.equal(kind,3,"only IMAGE_REL_AMD64_ADDR32NB accepted in metadata");
    assert.ok(symb.section===textSection.id||symb.section===xd.id,
       "unsupported unwind relocation target "+symb.name);
    items.push({site:where,section:symb.section===textSection.id?0:1,value:symb.value});
   }
  }return items;
 }
 relocs(textSection);
 const original=fs.readFileSync(blob,"utf8"),m=/static const unsigned char n63_decimal15_code\[\]=\{([\s\S]*?)\};/.exec(original);
 assert.ok(m,"historical decimal15 blob not found");
 const reference=Buffer.from((m[1].match(/0x[0-9a-fA-F]+/g)||[]).map(x=>parseInt(x,16)));
 assert.deepEqual(textCode,reference,"MSVC formatter machine bytes changed; cannot issue unwind for different code");
 assert.equal(symbolIndex.n63_decimal15_exact.value,1824);
 const pfix=relocs(pd),xfix=relocs(xd);
 const count=pd.size/12;
 const countNames=["n63_decimal15_exact","n63_mul64","n63_vs_pow10","n63_shift","n63_cmp"];
 assert.ok(countNames.every(name=>symbols.some(x=>x?.name===name)));
 const pdata=Buffer.from(b.subarray(pd.raw,pd.raw+pd.size)),xdata=Buffer.from(b.subarray(xd.raw,xd.raw+xd.size));
 const relocArray=(name,rows)=>"static const N77CoffReloc "+name+"[]={\n"+rows.map(q=>" {"+q.site+"u,"+q.section+"u,"+q.value+"u},").join("\n")+"\n};\n";
 const header=[
"/* N3TIR77. COFF unwind metadata extracted from the EXACT MSVC object",
" * whose reloc-linked .text matches the frozen n63_decimal15_code bytes.",
" * Do not modify arrays independently of nod3_ir63_decimal15_exact.c.",
" * Source machine SHA256: "+hash(textCode)+". */",
"#ifndef NOD3_IR77_DECIMAL15_UNWIND_H","#define NOD3_IR77_DECIMAL15_UNWIND_H",
"typedef struct {uint16_t site;uint8_t section;uint32_t value;} N77CoffReloc;",
"#define N77_PDATA_COUNT "+count+"u",
"#define N77_XDATA_SIZE "+xd.size+"u",
dump("n77_pdata_raw",pdata),dump("n77_xdata_raw",xdata),
relocArray("n77_pdata_fix",pfix),relocArray("n77_xdata_fix",xfix),
"#endif"].join("\n");
 fs.writeFileSync(out,header);
 assert.equal(count,19);
 console.log("[PASS] n77 generated from exact formatter COFF: 19 RUNTIME_FUNCTION, .xdata=344, relocs "+pfix.length+"+"+xfix.length+", code hash="+hash(textCode)+" header SHA="+hash(Buffer.from(header)));
});
