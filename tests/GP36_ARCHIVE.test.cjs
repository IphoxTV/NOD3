"use strict";
const{test}=require("node:test"),assert=require("node:assert/strict"),
fs=require("node:fs"),path=require("node:path"),crypto=require("node:crypto");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","gp36_ir");
const archive=path.resolve(root,"..","_NOD3_ARCHIVE","NOD3_GP35_RETIRED_GP36_20261117");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const old=[
 "BUILD_GP35_WINDOWS.bat","GP35_RELEASE_REPORT.md",
 "NOD3_GP35_NATIVE_TEXT_WINDOWS.zip",
 "src/nod3c_gp35_entry.c","build_general/gp35_ir",
 "tests/GP35_ARCHIVE.test.cjs","tests/GP35_DETACHED_SMOKE.test.cjs",
 "tests/GP35_FINAL_ACCEPTANCE.test.cjs","tests/GP35_INTEGRATED.test.cjs",
 "tests/gp35_package.py","tests/GP35_PACKAGE_ACCEPT.test.cjs",
 "tests/GP35_RELEASE_STAGE.test.cjs"
];
const live=[
 "tools/legacy-windows/BUILD_GP36_WINDOWS.bat","NOD3_GP36_HEAP_STRINGS_WINDOWS.zip",
 "src/nod3c.c","src/nod3c_gp36_entry.c","src/nod3_general_frontend.h",
 "src/nod3_native_pe64_gp29.c","src/nod3_ir30_core.h","src/nod3_ir30_emit.h",
 "src/nod3_ir31_core.h","src/nod3_ir31_emit.h","src/nod3_ir32_opt.h",
 "src/nod3_ir33_vreg.h","src/nod3_ir34_io.h","src/nod3_ir35_native_text.h",
 "src/nod3_ir35_text_frontend.h","src/nod3_ir36_heap.h",
 "build_general/gp36_ir/nod3c_gp36.exe","build_general/gp36_ir/stable_strings.exe",
 "examples/gp36_native/stable_strings.n3",
 "tests/GP36_HEAP_GATE.test.cjs","tests/GP36_DETACHED_SMOKE.test.cjs",
 "tests/GP36_RELEASE_STAGE.test.cjs","tests/GP36_PACKAGE_ACCEPT.test.cjs",
 "tests/gp36_package.py","docs/history/GP36_RELEASE_REPORT.md","docs/history/PROJECT_CURRENT_STATUS.md","README.md"
];
function walk(abs,rel,output){
 const s=fs.lstatSync(abs);assert.ok(!s.isSymbolicLink(),"Reject junction/symlink "+rel);
 if(s.isDirectory())for(const x of fs.readdirSync(abs))
   walk(path.join(abs,x),rel+"/"+x,output);
 else if(s.isFile())output.push({relative:rel,size:s.size,sha256:sha(abs)});
 else throw Error("Unexpected node "+rel);
}
test("Archive GP35 only after verified GP36 direct-native ZIP and independent clean PE, preserve shared sources",()=>{
 const accepted=JSON.parse(fs.readFileSync(path.join(build,"GP36_RELEASE_PASS.json"),"utf8")),
 pkg=JSON.parse(fs.readFileSync(path.join(build,"GP36_PACKAGE.json"),"utf8"));
 assert.equal(accepted.status,"PASS");
 assert.equal(pkg.status,"PASS");
 assert.equal(pkg.sha256,accepted.zip_sha256);
 assert.equal(sha(path.join(root,pkg.zip)),pkg.sha256);
 for(const rel of live)assert.ok(fs.existsSync(path.join(root,rel)),
  "Needed GP36 path missing "+rel);
 assert.ok(!fs.existsSync(archive),"Refuse overwrite of undocumented archive");
 const items=[];
 for(const rel of old){
  assert.ok(fs.existsSync(path.join(root,rel)),"Historical source missing "+rel);
  walk(path.join(root,rel),rel,items);
 }
 const bytes=items.reduce((n,x)=>n+x.size,0);
 const manifest={schema:"NOD3-GP36-archive-GP35-v1",mode:"MOVE_NOT_DELETE",
  source_root:root,archive,items:old,files:items,bytes};
 const moved=[];
 try{
  fs.mkdirSync(archive,{recursive:true});
  fs.writeFileSync(path.join(archive,"MANIFEST_SHA256.pending"),JSON.stringify(manifest,null,2)+"\n");
  for(const rel of old){
   const from=path.join(root,rel),to=path.join(archive,rel);
   fs.mkdirSync(path.dirname(to),{recursive:true});
   assert.ok(!fs.existsSync(to),"Archive collision "+rel);
   fs.renameSync(from,to);moved.push(rel);
  }
  for(const file of items){
   const target=path.join(archive,file.relative);
   assert.equal(fs.statSync(target).size,file.size,"Changed historical size "+file.relative);
   assert.equal(sha(target),file.sha256,"Changed historical SHA "+file.relative);
  }
  for(const rel of live)assert.ok(fs.existsSync(path.join(root,rel)),
   "Lost a necessary GP36 file "+rel);
  fs.renameSync(path.join(archive,"MANIFEST_SHA256.pending"),
   path.join(archive,"MANIFEST_SHA256.json"));
  const receipt={status:"PASS",archive,old_items:old.length,
   file_count:items.length,bytes,manifest_sha256:sha(path.join(archive,"MANIFEST_SHA256.json")),
   every_file_SHA256_verified:true,no_files_deleted:true,
   reused_GP29_GP35_modules_retained:true};
  fs.writeFileSync(path.join(build,"GP36_ARCHIVE_RECEIPT.json"),
    JSON.stringify(receipt,null,2)+"\n");
  console.log("[PASS] GP36 reversible cleanup: "+old.length+" GP35 items, "+
   items.length+" historical files ("+bytes+" bytes) all SHA256-verified, no deletion");
 }catch(error){
  const problems=[];
  for(const rel of moved.reverse()){
   const from=path.join(archive,rel),to=path.join(root,rel);
   try{fs.mkdirSync(path.dirname(to),{recursive:true});
    if(!fs.existsSync(to))fs.renameSync(from,to);
    else problems.push(rel+" destination already exists");
   }catch(e){problems.push(rel+": "+e.message)}
  }
  throw Error("GP36 archive failed "+error.message+"; rollback issues "+JSON.stringify(problems));
 }
});
