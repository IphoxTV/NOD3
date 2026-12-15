#!/usr/bin/env python3
"""NOD3 GP36 deterministic native PE64 source+compiler+sample ZIP."""
from pathlib import Path
import hashlib, json, zipfile, subprocess, os

ROOT=Path(__file__).resolve().parents[1]
BUILD=ROOT/"build_general"/"gp36_ir"
ARCHIVE=ROOT/"NOD3_GP36_HEAP_STRINGS_WINDOWS.zip"
digest=lambda b:hashlib.sha256(b).hexdigest()
proof=json.loads((BUILD/"GP36_HEAP_GATE.json").read_text(encoding="utf8"))
assert proof["status"]=="PASS" and proof["legacy_byte_identical"]
assert proof["many_dynamic_evaluations"]==150
assert proof["budget_exhaustion_exit"]==2
compiler=BUILD/"nod3c_gp36.exe"
assert compiler.stat().st_size>100000

sample=BUILD/"stable_strings.exe"
c=subprocess.run([str(compiler),"--ir36-native",
 str(ROOT/"examples/gp36_native/stable_strings.n3"),str(sample)],
 cwd=str(ROOT),capture_output=True,timeout=15)
assert c.returncode==0,(c.stdout,c.stderr)
assert sample.stat().st_size<20000

files=[
 "tools/legacy-windows/BUILD_GP36_WINDOWS.bat","README.md","docs/history/PROJECT_CURRENT_STATUS.md",
 "docs/history/GP36_RELEASE_REPORT.md","docs/GENERAL_LANGUAGE.md","docs/history/GENERAL_RELEASE_SCOPE.md",
 "docs/history/GP33_REALITY_AUDIT_2026-11-16.md",
 "src/nod3c.c","src/nod3c_gp36_entry.c",
 "src/nod3_general_frontend.h","src/nod3_native_pe64_gp29.c",
 "src/nod3_typed_ir.c","src/nod3_typed_ir.h",
 "src/nod3_ir30_core.h","src/nod3_ir30_emit.h",
 "src/nod3_ir31_core.h","src/nod3_ir31_emit.h",
 "src/nod3_ir32_opt.h","src/nod3_ir33_vreg.h",
 "src/nod3_ir34_io.h","src/nod3_ir35_text_frontend.h",
 "src/nod3_ir35_native_text.h","src/nod3_ir36_heap.h",
 "tests/GP36_DETACHED_SMOKE.test.cjs","tests/general_regression.py"
]
for folder in [
 "include","std","grammar","examples/general",
 "examples/gp29_shared_ir","examples/gp30_ir",
 "examples/gp31_ir","examples/gp34_native","examples/gp35_native",
 "examples/gp36_native","tests/fixtures"
]:
    files.extend(p.relative_to(ROOT).as_posix()
       for p in (ROOT/folder).rglob("*") if p.is_file())
entries=[(name,(ROOT/name).read_bytes()) for name in sorted(set(files))]
entries.extend([
 ("bin/nod3c_gp36.exe",compiler.read_bytes()),
 ("bin/stable_strings.exe",sample.read_bytes()),
 ("evidence/GP36_HEAP_GATE.json",(BUILD/"GP36_HEAP_GATE.json").read_bytes())
])
assert len(entries)==len({name for name,_ in entries})
manifest="".join(digest(data)+"  "+name+"\n"
                 for name,data in sorted(entries)).encode("ascii")
entries.append(("SHA256SUMS.txt",manifest))
temp=ARCHIVE.with_suffix(".zip.tmp")
with zipfile.ZipFile(temp,"w") as archive:
    for name,data in sorted(entries):
        info=zipfile.ZipInfo("NOD3_GP36_CURRENT/"+name,(2026,11,17,0,0,0))
        info.create_system=3
        info.external_attr=((0o100755 if name.endswith((".exe",".bat",".sh")) else 0o100644)<<16)
        archive.writestr(info,data,compress_type=zipfile.ZIP_DEFLATED,compresslevel=8)
with zipfile.ZipFile(temp) as archive:
    assert archive.testzip() is None
    assert len(archive.namelist())==len(entries)
    for name,data in entries:
        assert archive.read("NOD3_GP36_CURRENT/"+name)==data,name
os.replace(temp,ARCHIVE)
result={"status":"PASS","zip":ARCHIVE.name,
 "bytes":ARCHIVE.stat().st_size,"sha256":digest(ARCHIVE.read_bytes()),
 "entries":len(entries),"compiler_sha256":digest(compiler.read_bytes()),
 "native_sample_sha256":digest(sample.read_bytes()),
 "native_sample_bytes":sample.stat().st_size,
 "manifest_sha256":digest(manifest),
 "old_gp35_compiler_not_bundled":True,
 "direct_native_PE_target":True,"NOD3_1_0":"HOLD"}
(BUILD/"GP36_PACKAGE.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf8")
print("[PASS] GP36 deterministic ZIP "+ARCHIVE.name+" "+str(result["bytes"])+
 " bytes "+str(result["entries"])+" files SHA256 "+result["sha256"])
