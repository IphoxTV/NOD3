"use strict";
const {test}=require("node:test"),fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified");
const fmt=x=>Math.round(10*x/1048576)/10;
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
function walk(rel,files=[]){
 const dir=path.join(root,rel);if(!fs.existsSync(dir))return files;
 for(const entry of fs.readdirSync(dir,{withFileTypes:true})){
  if(entry.isSymbolicLink()||entry.name===".git"||entry.name==="node_modules")continue;
  const target=path.join(rel,entry.name),abs=path.join(root,target);
  if(entry.isDirectory())walk(target,files);
  else if(entry.isFile()){const s=fs.statSync(abs);files.push({rel:target.replace(/\\/g,"/"),size:s.size,ext:path.extname(entry.name).toLowerCase(),modified:s.mtime.toISOString()});}
 }
 return files;
}
test("NOD3 project full on-disk inventory / audit evidence",()=>{
 const areas=["src","tests","include","examples","grammar","std","build_general"];
 const groups={},all=[];
 for(const area of areas){
  const files=walk(area);all.push(...files);
  const byExt={};
  for(const f of files){const x=byExt[f.ext||"no_extension"]||(byExt[f.ext||"no_extension"]={count:0,bytes:0});x.count++;x.bytes+=f.size;}
  groups[area]={files:files.length,mb:fmt(files.reduce((s,f)=>s+f.size,0)),byExtension:byExt,
   largest:files.slice().sort((a,b)=>b.size-a.size).slice(0,7).map(f=>({name:f.rel,MiB:fmt(f.size)}))};
 }
 const rootEntries=fs.readdirSync(root,{withFileTypes:true});
 const rootFiles=rootEntries.filter(e=>e.isFile()).map(e=>{const p=path.join(root,e.name),s=fs.statSync(p);return {rel:e.name,size:s.size,ext:path.extname(e.name).toLowerCase()};});
 const totals={source:groups.src.files,header_c_source:all.filter(f=>f.rel.startsWith("src/")&&[".c",".h"].includes(f.ext)).length,
  test_cjs:all.filter(f=>f.rel.startsWith("tests/")&&f.rel.endsWith(".test.cjs")).length,
  examples_n3:all.filter(f=>f.rel.startsWith("examples/")&&f.ext===".n3").length,
  root_md:rootFiles.filter(f=>f.ext===".md").length,
  root_obj:rootFiles.filter(f=>f.ext===".obj").length,
  root_obj_mib:fmt(rootFiles.filter(f=>f.ext===".obj").reduce((a,f)=>a+f.size,0)),
  tracked_areas_MiB:fmt(all.reduce((a,f)=>a+f.size,0)),
  root_files_MiB:fmt(rootFiles.reduce((a,f)=>a+f.size,0))};
 const binaries=["build_general/unified/nod3c_unified.exe","build_general/gp36_ir/nod3c_gp36.exe","NOD3_GP36_HEAP_STRINGS_WINDOWS.zip"].map(rel=>{
  const p=path.join(root,rel);return fs.existsSync(p)?{file:rel,bytes:fs.statSync(p).size,sha256:sha(p)}:{file:rel,missing:true};
 });
 const tests=all.filter(f=>f.rel.startsWith("tests/")&&f.rel.endsWith(".test.cjs"));
 const tagCount={};
 for(const t of tests){const segment=/MACRO_A_([A-Z0-9]+)_/.exec(path.basename(t.rel));const type=segment?segment[1]:"OTHER";tagCount[type]=(tagCount[type]||0)+1;}
 const recentGates=all.filter(f=>f.rel.startsWith("build_general/unified/")&&/MACRO_A_R3[BCDDE]_.*GATE\.json$/i.test(f.rel));
 const gateSummary=[];
 for(const gate of recentGates){try{const r=JSON.parse(fs.readFileSync(path.join(root,gate.rel),"utf8"));gateSummary.push({file:path.basename(gate.rel),status:r.status||null});}catch{gateSummary.push({file:path.basename(gate.rel),status:"PARSE_FAILED"})}}
 const source=all.filter(f=>f.rel.startsWith("src/")&&[".c",".h"].includes(f.ext));
 const hotspots=source.slice().sort((a,b)=>b.size-a.size).slice(0,15).map(f=>({file:f.rel,kb:Math.round(f.size/1024)}));
 const scripts=rootFiles.filter(f=>[".bat",".sh"].includes(f.ext)).map(f=>f.rel);
 const report={schema:"NOD3-R3E-real-disk-audit-inventory-v1",groups,totals,binaries,
  scriptEntrypoints:scripts,testNamePrefixes:tagCount,
  sourceHotspots:hotspots,recentReceiptCount:gateSummary.length,recentReceiptStatuses:gateSummary,
  caveat:"Inventory only. Historical receipts are not rerun tests. Empty folders and paths outside project excluded."};
 fs.writeFileSync(path.join(build,"NOD3_R3E_ONDISK_PROJECT_INVENTORY.json"),JSON.stringify(report,null,2)+"\n");
 console.log("PROJECT_INVENTORY "+JSON.stringify({totals,binaries,scripts,sourceHotspots:hotspots,
  testNames:tagCount,areaSummary:Object.fromEntries(Object.entries(groups).map(([k,v])=>[k,{files:v.files,MiB:v.mb}])),
  recentReceiptCount:gateSummary.length},null,2));
});