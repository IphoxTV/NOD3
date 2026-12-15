"use strict";
const {test}=require("node:test"),assert=require("node:assert/strict"),
 fs=require("node:fs"),path=require("node:path"),cp=require("node:child_process"),crypto=require("node:crypto");
const {buildZip}=require("./helpers/deterministic_zip.cjs");
const root=path.resolve(__dirname,".."),build=path.join(root,"build_general","unified"),compiler=path.join(build,"nod3c_unified.exe");
const gp=path.join(root,"build_general","gp36_ir","nod3c_gp36.exe"),gpzip=path.join(root,"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip");
const sha=p=>crypto.createHash("sha256").update(fs.readFileSync(p)).digest("hex");
const run=(cmd,args,cwd,env=process.env,t=18000)=>cp.spawnSync(cmd,args,{cwd,env,encoding:"utf8",windowsHide:true,timeout:t,maxBuffer:1000000});
function ps(script,cwd){return run("powershell.exe",["-NoProfile","-NonInteractive","-ExecutionPolicy","Bypass","-Command",script],cwd,process.env,24000);}
function q(p){return "'"+p.replace(/'/g,"''")+"'";}
test("R4.2 native preview ZIP: deterministic file manifest, unpacked no-toolchain compile and execute, GP36 immutable",()=>{
 const frozen={cc:sha(compiler),gp:sha(gp),zip:sha(gpzip)};
 const dir=path.join(build,"macro_a_r42_preview_packaging"),stage=path.join(dir,"stage"),unpack=path.join(dir,"unpacked");
 const dest=path.join(root,"build_general","release");
 const oldZip=path.join(dest,"NOD3_R3G2_NATIVE_PREVIEW_WIN64.zip");
 const oldChecksum=path.join(dest,"NOD3_R3G2_NATIVE_PREVIEW_WIN64_SHA256.txt");
 const priorZip=path.join(dest,"NOD3_R4_1_NATIVE_PREVIEW_WIN64.zip");
 const priorChecksum=path.join(dest,"NOD3_R4_1_NATIVE_PREVIEW_WIN64_SHA256.txt");
 fs.mkdirSync(stage,{recursive:true});fs.mkdirSync(unpack,{recursive:true});fs.mkdirSync(dest,{recursive:true});
 const historicalChecksumBefore=fs.existsSync(oldChecksum)?sha(oldChecksum):null;
 const priorChecksumBefore=fs.existsSync(priorChecksum)?sha(priorChecksum):null;
 if(priorChecksumBefore)assert.equal(
  fs.readFileSync(priorChecksum,"utf8").trim(),sha(priorZip)+"  "+path.basename(priorZip),
  "R4.1 checksum mismatch");
 if(historicalChecksumBefore)assert.equal(
  fs.readFileSync(oldChecksum,"utf8").trim(),sha(oldZip)+"  "+path.basename(oldZip),
  "historical R3G2 checksum does not match historical archive");
 try{
  const files=[
   ["nod3c.exe",compiler],
   ["examples/main.n3",path.join(root,"examples","general_ir","ir77_all_helpers.n3")],
   ["examples/graphs/parabola.n3",path.join(root,"examples","general","graphs","parabola.n3")],
   ["examples/auto_gc.n3",path.join(root,"examples","general_ir","native_auto_gc_recursive_roots.n3")],
   ["examples/unicode_guard.n3",path.join(root,"examples","general_ir","native_ir79_unicode_guard.n3")]
  ];
  for(const [relative,origin] of files){
   const target=path.join(stage,...relative.split("/"));fs.mkdirSync(path.dirname(target),{recursive:true});
   fs.copyFileSync(origin,target);
  }
  const readme=[
   "NOD3 — PRIVATE WIN64 NATIVE PREVIEW R4.2 (IR79 SAFE PATHS)",
   "STATUS: EXPERIMENTAL, NOT STABLE NOD3 1.0. No license for public redistribution is implied.",
   "",
   "From a Windows terminal opened in the extracted directory:",
   "  nod3c.exe --version",
   "  nod3c.exe --ir76-native-aslr-unwind examples\\main.n3 application.exe",
   "  application.exe alpha \"two words\"",
   "",
   "Expected stdout: 0.3; exit code: 2 (two command-line arguments).",
   "",
   "New experimental combined runtime (automatic GC + ASLR + Win64 unwind):",
   "  nod3c.exe --ir79-native-auto-gc-aslr-unwind examples\\auto_gc.n3 auto_gc.exe",
   "  auto_gc.exe",
   "Expected output: prealive / true / alive / true (one line each).",
   "",
   "IR79 FILE PATH PROTECTION: UTF-8 non-ASCII names are rejected until",
   "the native WinAPI-W path backend is qualified; no silent mojibake names.",
   "  nod3c.exe --ir79-native-auto-gc-aslr-unwind examples\\unicode_guard.n3 guard.exe",
   "  guard.exe",
   "Expected output: false / invalid_path / false (one line each).",
   "No file should be created by the guarded example.",
   "Historical --ir43-native-tagged still uses ANSI paths; do NOT use",
   "that historical mode with non-ASCII filenames.",

   "Compiler produces a Windows AMD64 PE64 executable directly; no C compiler is",
   "needed to compile the supported .n3 subset or to execute the generated EXE.",
   "The sample uses a graph file at examples\\graphs\\parabola.n3.",
   "",
   "KNOWN LIMITATIONS: typed-native <=32 functions/4 args, bounded graph and strings,",
   "WinAPI ANSI paths/32KiB native file reads; IR76 does not enable auto-GC,",
   "IR79 enables experimental auto-GC plus ASLR and unwind; NOT release-qualified,",
   "no qualified full SEH/ABI or DIR64 relocation audit, no sandbox, no stable API.",
   "Do not run untrusted NOD3 programs with sensitive filesystem privileges.",
   "",
   "MANIFEST.json lists SHA-256 of every payload file.",
   "ZIP contents are sorted and timestamps normalized for reproducible builds.",
   "GP36 stable checkpoint is intentionally NOT included or modified.",
   "See repository docs/history/NOD3_1_0_RELEASE_GATES.md for promotion requirements.",
   ""
  ].join("\r\n");
  fs.writeFileSync(path.join(stage,"README_PREVIEW.txt"),readme);
  const payload=["nod3c.exe","README_PREVIEW.txt","examples/main.n3","examples/graphs/parabola.n3","examples/auto_gc.n3","examples/unicode_guard.n3"];
  const manifest={schema:"NOD3-native-preview-r4_2-win64-v1",checkpoint:"R4.2 / IR79 Unicode file-path guard",status:"EXPERIMENTAL_ONLY",
   compiler_sha256:frozen.cc,platform:"Windows AMD64",stable_release:false,auto_gc_combined_with_unwind:true,
   files:payload.map(name=>({name,sha256:sha(path.join(stage,...name.split("/"))),
    size:fs.statSync(path.join(stage,...name.split("/"))).size}))};
  fs.writeFileSync(path.join(stage,"MANIFEST.json"),JSON.stringify(manifest,null,2)+"\n");
  const candidate=path.join(dir,"candidate.zip");
  const archiveFiles=[...payload,"MANIFEST.json"].map(name=>({
   name,bytes:fs.readFileSync(path.join(stage,...name.split("/")))
  }));
  assert.throws(()=>buildZip([{name:"../escape",bytes:Buffer.from("x")}]),/Unsafe ZIP/);
  assert.throws(()=>buildZip([{name:"dup.txt",bytes:Buffer.from("a")},{name:"dup.txt",bytes:Buffer.from("b")}]),/Duplicate ZIP/);
  const archive1=buildZip(archiveFiles),archive2=buildZip(archiveFiles.slice().reverse());
  assert.deepEqual(archive1,archive2,"same file content but different input order must yield identical ZIP bytes");
  fs.writeFileSync(candidate,archive1);
  assert.ok(fs.statSync(candidate).size>100000);
  const extract=ps("Expand-Archive -LiteralPath "+q(candidate)+" -DestinationPath "+q(unpack)+" -Force",dir);
  assert.equal(extract.status,0,"Expand-Archive "+extract.stderr+" "+extract.stdout);
  const parsed=JSON.parse(fs.readFileSync(path.join(unpack,"MANIFEST.json"),"utf8"));
  assert.deepEqual(parsed,manifest);
  for(const item of parsed.files)assert.equal(sha(path.join(unpack,...item.name.split("/"))),item.sha256,"package corruption "+item.name);
  const env={SystemRoot:process.env.SystemRoot||"C:\\Windows",WINDIR:process.env.WINDIR||"C:\\Windows",
   ComSpec:path.join(process.env.SystemRoot||"C:\\Windows","System32","cmd.exe"),
   Path:path.join(process.env.SystemRoot||"C:\\Windows","System32")};
  const cc=path.join(unpack,"nod3c.exe");
  const version=run(cc,["--version"],unpack,env);
  assert.equal(version.status,0,"unpacked --version "+version.stderr);
  assert.match(version.stdout,/1\.0 HOLD/);
  const generated=path.join(unpack,"application.exe");
  const compile=run(cc,["--ir76-native-aslr-unwind",path.join(unpack,"examples","main.n3"),generated],unpack,env);
  assert.equal(compile.status,0,"no-toolchain compile "+compile.stdout+" "+compile.stderr);
  for(const args of [[],["alpha"],["alpha","two words"]]){
   const actual=run(generated,args,unpack,env);
   assert.equal(actual.status,args.length,"standalone EXE exit "+actual.stderr);
   assert.equal(actual.stdout.replace(/\r\n/g,"\n"),"0.3\n","standalone stdout");
  }
  const autoExe=path.join(unpack,"auto_gc.exe");
  const autoBuild=run(cc,["--ir79-native-auto-gc-aslr-unwind",
    path.join(unpack,"examples","auto_gc.n3"),autoExe],unpack,env);
  assert.equal(autoBuild.status,0,"IR79 unpacked build "+autoBuild.stdout+" "+autoBuild.stderr);
  const autoResult=run(autoExe,[],unpack,env);
  assert.equal(autoResult.status,0,"IR79 unpacked execution "+autoResult.stderr);
  assert.equal(autoResult.stdout.replace(/\r\n/g,"\n"),"prealive\ntrue\nalive\ntrue\n");
  const guarded=path.join(unpack,"guard.exe");
  const gBuild=run(cc,["--ir79-native-auto-gc-aslr-unwind",
    path.join(unpack,"examples","unicode_guard.n3"),guarded],unpack,env);
  assert.equal(gBuild.status,0,"R4.2 guard compilation "+gBuild.stderr);
  const gRun=run(guarded,[],unpack,env);
  assert.equal(gRun.status,0,"R4.2 guard runtime "+gRun.stderr);
  assert.equal(gRun.stdout.replace(/\r\n/g,"\n"),"false\ninvalid_path\nfalse\n");
  assert.ok(!fs.existsSync(path.join(unpack,"café.txt")),
    "guarded Unicode path unexpectedly created file");
  assert.equal(sha(compiler),frozen.cc);assert.equal(sha(gp),frozen.gp);assert.equal(sha(gpzip),frozen.zip);
  const name="NOD3_R4_2_NATIVE_PREVIEW_WIN64.zip";
  let final=path.join(dest,name);
  if(fs.existsSync(final)){
   if(sha(final)===sha(candidate)){fs.rmSync(candidate);}else{
    final=path.join(dest,"NOD3_R4_2_NATIVE_PREVIEW_WIN64_REBUILT_"+sha(candidate).slice(0,10)+".zip");
    fs.renameSync(candidate,final);
   }
  }else fs.renameSync(candidate,final);
  const receipt={status:"PASS_RESTRICTED",schema:"NOD3-R4_2-private-preview-packaging-v1",
   artifact:final,bytes:fs.statSync(final).size,sha256:sha(final),payload_files:manifest.files,
   isolated_extraction:true,restricted_PATH_no_MSVC:true,native_compiler_runs_unpacked:true,
   native_executable_runs_unpacked:true,runtime_argument_cases:3,
   experimental_IR79_combined_compiled_and_ran_unpacked:true,
   unicode_guard_compiled_and_ran_unpacked:true,
   nonascii_filename_fail_closed:true,
   actually_clean_windows_host_verified:false,reproducible_zip_bit_identical_qualified:true,
   reproducible_on_same_node_zlib_and_inputs:true,
   archive_rejects_traversal_and_duplicate_entries:true,
   historical_preview_checksum_preserved:historicalChecksumBefore!==null,
   prior_R4_1_checksum_preserved:priorChecksumBefore!==null,
   stable_1_0_release:false,compiler_sha256:frozen.cc,gp36_sha256:frozen.gp,gp36_zip_sha256:frozen.zip};
  fs.writeFileSync(path.join(build,"MACRO_A_R42_PREVIEW_PACKAGE_GATE.json"),JSON.stringify(receipt,null,2)+"\n");
  const currentChecksum=path.join(dest,"NOD3_R4_2_NATIVE_PREVIEW_WIN64_SHA256.txt");
  fs.writeFileSync(currentChecksum,receipt.sha256+"  "+path.basename(final)+"\r\n");
  assert.equal(fs.readFileSync(currentChecksum,"utf8").trim(),sha(final)+"  "+path.basename(final));
  if(historicalChecksumBefore)assert.equal(sha(oldChecksum),historicalChecksumBefore,
    "new packaging modified historical R3G2 checksum");
  if(priorChecksumBefore)assert.equal(sha(priorChecksum),priorChecksumBefore,
    "new packaging modified previous R4.1 checksum");
  console.log("[PASS R4] packaged preview bytes="+receipt.bytes+" sha256="+receipt.sha256+"; extracted compiler and 3 native runs without MSVC PATH");
  console.log("ARTIFACT "+final);
 }finally{fs.rmSync(dir,{recursive:true,force:true,maxRetries:8,retryDelay:180});}
});