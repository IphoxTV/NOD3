#!/usr/bin/env python3
"""Blocco B maturita2: PE64 function ceiling + tree-shaking.

Covers:
  * IR79 ceiling raised 256 -> 1024 functions (General GP_MAXFUNC),
    including the 1024 accept / 1025 reject boundary;
  * tree-shaking of functions/literals unreachable from main on the
    PE64 tagged profiles (counts via NOD3_TREE_SHAKE_REPORT,
    A/B size via NOD3_NO_TREE_SHAKE), closures through the
    generated __fn_dispatch staying sound;
  * main returning int/num/nil/any with General exit-code semantics;
  * split-allocation unwind prologue for frames > 240 bytes
    (>24 locals), with a structural .pdata/.xdata unwind simulation;
  * while(true){...return...} fallthrough accepted by the auto-GC
    verifier (std json/csv/regex shape), missing-return exit 2;
  * the maturita gestionale compiled IR79 and executed in the
    existing Unicorn PE emulator (tests/superare2_pe64_agent_
    integration.py Emu), byte-identical stdout/exit/files vs the
    General backend on the same scenarios.

Emulator evidence only: real-Windows execution (in particular the
split-allocation unwind record) is still owed to Windows CI.

Usage: PYTHONNOUSERSITE=0 python3 bench/maturita2/test_b.py
       [--skip-gestionale] [--asan]
(Unicorn lives in the user site-packages in this workspace.)
"""
from __future__ import annotations
import importlib.util
import os
import pathlib
import re
import shutil
import statistics
import struct
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
CC = os.environ.get("CC", "gcc")
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
IR79 = "--ir79-native-auto-gc-aslr-unwind"
PASS = 0


def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")


def load_emu():
    spec = importlib.util.spec_from_file_location(
        "pe64_emu", ROOT / "tests/superare2_pe64_agent_integration.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


EMU = load_emu()


def build_unified(tmp: pathlib.Path, asan=False) -> pathlib.Path:
    exe = tmp / ("nod3c_unified_asan" if asan else "nod3c_unified")
    cmd = [CC, "-O1", "-std=gnu11", "-w",
           f"-I{ROOT}/bench/superare/pe64_stub", f"-I{ROOT}/include",
           f"-I{ROOT}/src", str(ROOT / "src/nod3c_unified_entry.c"),
           str(ROOT / "src/nod3_typed_ir.c"), "-o", str(exe), "-lm"]
    if asan:
        cmd[1:1] = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    p = subprocess.run(cmd, capture_output=True, text=True)
    assert p.returncode == 0, f"unified build: {p.stderr[-3000:]}"
    return exe


def build_general_compiler(tmp: pathlib.Path) -> pathlib.Path:
    exe = tmp / "nod3c_general"
    p = subprocess.run([CC, "-O2", "-std=c11", "-w",
                        f"-I{ROOT}/include", str(ROOT / "src/nod3c.c"),
                        "-lm", "-o", str(exe)],
                       capture_output=True, text=True)
    assert p.returncode == 0, f"general compiler build: {p.stderr[-3000:]}"
    return exe


def emit(unified, src: pathlib.Path, exe: pathlib.Path, extra_env=None):
    env = dict(ENV)
    if extra_env:
        env.update(extra_env)
    t0 = time.perf_counter()
    p = subprocess.run([str(unified), IR79, str(src), str(exe)],
                       capture_output=True, text=True, env=env, cwd=ROOT)
    return p, time.perf_counter() - t0


def shake_counts(stderr: str):
    m = re.search(r"tree-shake\] functions (\d+)->(\d+) literals (\d+)->(\d+)",
                  stderr)
    assert m, f"no tree-shake report in stderr: {stderr}"
    return tuple(int(g) for g in m.groups())


class FastEmu(EMU.Emu):
    """Same emulator, but the code hook is ranged to the WinAPI stub
    page. The stock hook fires on every instruction and only acts
    at stub addresses (dict lookup, else return); ranging it is
    semantics-identical and orders of magnitude faster on a
    371-function program. Sentinel and import stubs all live in
    [stub_base, stub_base+0x10000)."""

    def run(self, max_insn=2_000_000_000):
        import struct as _struct
        from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_CODE
        from unicorn.x86_const import UC_X86_REG_RSP, UC_X86_REG_RIP
        uc = Uc(UC_ARCH_X86, UC_MODE_64)
        self.uc = uc
        img = (self.size_image + 0xfff) & ~0xfff
        uc.mem_map(self.base, img)
        uc.mem_write(self.base, self.data[:0x400])
        for vaddr, vsize, rawoff, rawsize in self.secs:
            if rawsize:
                uc.mem_write(self.base + vaddr,
                             self.data[rawoff:rawoff + rawsize])
        stack_base, stack_size = 0x100000000, 16 * 1024 * 1024
        uc.mem_map(stack_base, stack_size)
        uc.mem_write(stack_base, b"\xaa" * stack_size)
        uc.mem_map(self.heap_ptr, 256 * 1024 * 1024)
        uc.mem_map(self.stub_base, 0x10000)
        uc.mem_write(self.stub_base, b"\xc3" * 0x10000)
        cmdline = self.stub_base + 0xf000
        text = "program" + "".join(" " + a for a in self.args)
        uc.mem_write(cmdline, text.encode() + b"\0")
        self.cmdline = cmdline
        for i, (nm, iat_rva) in enumerate(self.imports):
            addr = self.stub_base + i * 16
            self.stub_names[addr] = nm
            uc.mem_write(self.base + iat_rva, _struct.pack("<Q", addr))
        rsp = stack_base + stack_size - 0x1000
        uc.mem_write(rsp, _struct.pack("<Q", self.stub_base + 0xff00))
        self.stub_names[self.stub_base + 0xff00] = "__sentinel"
        uc.reg_write(UC_X86_REG_RSP, rsp)
        uc.hook_add(UC_HOOK_CODE, self._hook,
                    begin=self.stub_base, end=self.stub_base + 0x10000)
        try:
            uc.emu_start(self.base + self.entry, 0, count=max_insn)
        except Exception as e:
            if self.exit_code is None:
                raise RuntimeError(
                    f"emu fault rip={uc.reg_read(UC_X86_REG_RIP):#x}: {e}")
        return self.exit_code


def run_emu(exe, args=None, files=None, dirs=None, env=None, stdin=b""):
    emu = FastEmu(exe, files or {}, dirs or [], env or {},
                  args or [], stdin, str(ROOT))
    code = emu.run()
    return code, bytes(emu.stdout), bytes(emu.stderr), \
        {k: bytes(v) for k, v in emu.files.items()}


def probe(unified, tmp, name, src, expect_exit, expect_out,
          args=None, extra_env=None):
    s = tmp / f"{name}.n3"
    s.write_text(src)
    exe = tmp / f"{name}.exe"
    p, _ = emit(unified, s, exe,
                {"NOD3_TREE_SHAKE_REPORT": "1", **(extra_env or {})})
    ok(p.returncode == 0 and exe.exists(), f"{name}_emit", p.stderr)
    code, out, err, _ = run_emu(exe, args=args)
    ok(code == expect_exit and out == expect_out, f"{name}_run",
       f"exit={code} out={out!r} err={err!r}")
    return p, exe


def chain_src(n):
    lines = [f"fn f{i}(x: int) -> int {{ return f{i+1}(x + 1); }}"
             for i in range(n)]
    lines.append(f"fn f{n}(x: int) -> int {{ return x; }}")
    lines.append(f"fn main() -> int {{ print(f0(0)); return 0; }}")
    return "\n".join(lines) + "\n"


def parse_pdata(data: bytes):
    """Return [(begin_rva, end_rva, unwind_info_bytes)] from .pdata."""
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt = pe + 24
    exc_rva, exc_size = struct.unpack_from("<II", data, opt + 112 + 3 * 8)
    secs = []
    for i in range(nsec):
        off = opt + 240 + i * 40
        vsize, vaddr, rawsize, rawoff = struct.unpack_from(
            "<IIII", data, off + 8)
        secs.append((vaddr, vsize, rawoff, rawsize))

    def rva2off(rva):
        for vaddr, vsize, rawoff, rawsize in secs:
            if vaddr <= rva < vaddr + max(vsize, rawsize):
                return rawoff + (rva - vaddr)
        raise ValueError(hex(rva))

    records = []
    for i in range(exc_size // 12):
        begin, end, unwind = struct.unpack_from(
            "<III", data, rva2off(exc_rva) + i * 12)
        uoff = rva2off(unwind)
        count = data[uoff + 2]
        size = 4 + ((count + 1) // 2) * 4
        records.append((begin, end, data[uoff:uoff + size]))
    return records


def simulate_unwind(info: bytes, rsp: int, rbp: int):
    """Replay UNWIND_INFO codes in order (reverse prologue) and
    return the RSP the unwinder ends with. PUSH_NONVOL: RSP+=8;
    ALLOC_LARGE info0: RSP+=next_slot*8; SET_FPREG: RSP=FP-offset*16.
    """
    assert info[0] & 0x07 == 1, "UNWIND_INFO version"
    frame_reg = info[3] & 0x0F
    frame_off = info[3] >> 4
    assert frame_reg == 5, f"frame reg {frame_reg} != RBP"
    count = info[2]
    slots = [struct.unpack_from("<H", info, 4 + i * 2)[0]
             for i in range(count)]
    i = 0
    while i < count:
        code_off = slots[i] & 0xFF
        op = (slots[i] >> 8) & 0x0F
        opinfo = (slots[i] >> 12) & 0x0F
        if op == 0:      # UWOP_PUSH_NONVOL
            rsp += 8
        elif op == 1:    # UWOP_ALLOC_LARGE, info 0: size/8 next slot
            assert opinfo == 0
            rsp += slots[i + 1] * 8
            i += 1
        elif op == 3:    # UWOP_SET_FPREG
            rsp = rbp - frame_off * 16
        else:
            raise AssertionError(f"unexpected unwind op {op} @{code_off}")
        i += 1
    return rsp


def test_probes(unified, tmp):
    # main return shapes (General exit-code semantics)
    probe(unified, tmp, "main_any",
          'fn main() { print("any"); return 7; }\n', 7, b"any\n")
    probe(unified, tmp, "main_nil",
          'fn main() { print("nil"); }\n', 0, b"nil\n")
    probe(unified, tmp, "main_any_nil",
          'fn main() { print("anil"); return nil; }\n', 0, b"anil\n")
    probe(unified, tmp, "main_num",
          'fn main() -> num { print("num"); return 3; }\n', 3, b"num\n")
    probe(unified, tmp, "main_any_str",
          'fn main() { print("str"); return "x"; }\n', 2, b"str\n")
    probe(unified, tmp, "main_any_bool",
          'fn main() { print("bool"); return true; }\n', 2, b"bool\n")
    probe(unified, tmp, "main_any_big",
          'fn main() { return 300; }\n', 2, b"")
    probe(unified, tmp, "main_int",
          'fn main() -> int { print("int"); return 5; }\n', 5, b"int\n")

    # ceiling: 400 reachable functions (old cap 256), then boundary
    p, _ = probe(unified, tmp, "chain400", chain_src(400), 0, b"400\n")
    ok(shake_counts(p.stderr)[:2] == (402, 402), "chain400_counts",
       p.stderr)
    s = tmp / "chain1023.n3"
    s.write_text(chain_src(1022))  # 1022 + f1022 + main = 1024
    exe = tmp / "chain1023.exe"
    p, dt = emit(unified, s, exe, {"NOD3_TREE_SHAKE_REPORT": "1"})
    ok(p.returncode == 0 and shake_counts(p.stderr)[:2] == (1024, 1024),
       "ceiling_1024_accept", p.stderr)
    print(f"INFO chain1024 compile {dt:.2f}s exe {exe.stat().st_size} B")
    s = tmp / "chain1024.n3"
    s.write_text(chain_src(1023))  # 1025 functions total
    p, _ = emit(unified, s, tmp / "chain1024.exe")
    # frontend GP_MAXFUNC=1024 rejects first ("too many functions");
    # the IR check is the same bound stated for the unified path.
    ok(p.returncode != 0 and ("too many functions" in p.stderr or
                              "1..1024 functions" in p.stderr),
       "ceiling_1025_reject", p.stderr)

    # large frame: 40 locals -> frame 368 > 240, split allocation
    body = ["fn big(a: int) -> int {"]
    body += [f"  let v{i}: int = a + {i};" for i in range(40)]
    body.append("  return " + " + ".join(f"v{i}" for i in range(40)) + ";")
    body.append("}")
    body.append('fn main() -> int { print(big(1)); return 0; }')
    _, exe = probe(unified, tmp, "bigframe", "\n".join(body) + "\n",
                   0, b"820\n")
    records = parse_pdata(exe.read_bytes())
    large = [r for r in records if r[2][1] == 29]  # SizeOfProlog 29
    ok(len(large) == 1, "bigframe_unwind_record",
       f"records={[(r[0], r[2][1], r[2][2]) for r in records]}")
    begin, end, info = large[0]
    # entry RSP (return address) = R; after prologue RSP = R-40-368,
    # RBP = R-40. Unwind must restore RSP to R.
    entry_rsp = 0x100000
    restored = simulate_unwind(info, entry_rsp - 40 - 368, entry_rsp - 40)
    ok(restored == entry_rsp, "bigframe_unwind_simulation",
       f"restored={restored:#x} info={info.hex()}")

    # while(true) fallthrough + missing return trap
    probe(unified, tmp, "whiletrue",
          "fn f(x: int) -> int {\n"
          "  while (true) {\n"
          "    if (x > 0) { return x; }\n"
          "    return 0;\n"
          "  }\n"
          "}\n"
          "fn main() -> int { print(f(3)); return 0; }\n",
          0, b"3\n")
    probe(unified, tmp, "missing_return",
          "fn f(x: int) -> int {\n"
          "  if (x > 0) { return x; }\n"
          "}\n"
          "fn main() -> int { print(f(0 - 1)); return 0; }\n",
          2, b"")

    # tree-shaking: import std modules, use almost nothing
    src = ('import text;\nimport list;\nimport sort;\nimport json;\n'
           'fn main() -> int { print(trim("  ciao  ")); return 0; }\n')
    p, exe = probe(unified, tmp, "std_shake", src, 0, b"ciao\n")
    before, after, lit_before, lit_after = shake_counts(p.stderr)
    ok(after < before and lit_after < lit_before, "std_shake_counts",
       p.stderr)
    s = tmp / "std_shake.n3"
    exe_full = tmp / "std_shake_full.exe"
    p2, _ = emit(unified, s, exe_full, {"NOD3_NO_TREE_SHAKE": "1"})
    ok(p2.returncode == 0, "std_noshake_emit", p2.stderr)
    code, out, _, _ = run_emu(exe_full)
    ok(code == 0 and out == b"ciao\n", "std_noshake_run", f"{code} {out!r}")
    print(f"INFO std_shake functions {before}->{after} "
          f"literals {lit_before}->{lit_after} "
          f"exe {exe_full.stat().st_size}->{exe.stat().st_size} B")
    ok(exe.stat().st_size < exe_full.stat().st_size, "std_shake_smaller")

    # closures: dead function containing a lambda stays sound through
    # __fn_dispatch; live indirect call still works after renumbering
    src = ("fn dead(x: int) -> int {\n"
           "  let g = fn(y: int) -> int { return y + 100; };\n"
           "  return g(x);\n"
           "}\n"
           "fn apply(f: fn, v: int) -> int { return f(v); }\n"
           "fn main() -> int {\n"
           "  let inc = fn(y: int) -> int { return y + 1; };\n"
           "  print(apply(inc, 41));\n"
           "  return 0;\n"
           "}\n")
    probe(unified, tmp, "closure_shake", src, 0, b"42\n")

    # agent program still emits/runs after the fn-name table growth
    src = ("intent agent, ops 100000, time_ms 60000, memory_kb 65536, "
           "output_bytes 100000, seed 7;\n"
           "capabilities file_read \"bench/maturita\";\n"
           "fn helper(x: int) -> int { return x * 2; }\n"
           "fn main() -> int { print(helper(21)); return 0; }\n")
    s = tmp / "agent_small.n3"
    s.write_text(src)
    exe = tmp / "agent_small.exe"
    p, _ = emit(unified, s, exe, {"NOD3_TREE_SHAKE_REPORT": "1"})
    ok(p.returncode == 0, "agent_small_emit", p.stderr)
    code, out, err, files = run_emu(
        exe, env={"NOD3_AUDIT_FILE": "audit.log"})
    ok(code == 0 and out == b"42\n", "agent_small_run",
       f"{code} {out!r} {err!r} {files}")


def general_build(general_cc, tmp, src: pathlib.Path, name):
    c_file = tmp / f"{name}.c"
    exe = tmp / name
    p = subprocess.run([str(general_cc), "--general", str(src), str(c_file)],
                       capture_output=True, text=True, env=ENV, cwd=ROOT)
    assert p.returncode == 0, f"general emit {name}: {p.stderr}"
    p = subprocess.run([CC, "-O2", "-std=c11", "-w", f"-I{ROOT}/include",
                        str(c_file), "-lm", "-o", str(exe)],
                       capture_output=True, text=True)
    assert p.returncode == 0, f"general cc {name}: {p.stderr[-2000:]}"
    return exe


def test_gestionale(unified, tmp):
    src = ROOT / "bench/maturita/gestionale.n3"
    exe = tmp / "gestionale.exe"
    times = []
    for _ in range(3):
        p, dt = emit(unified, src, exe, {"NOD3_TREE_SHAKE_REPORT": "1"})
        assert p.returncode == 0, f"gestionale IR79 emit: {p.stderr}"
        times.append(dt)
    before, after, lit_before, lit_after = shake_counts(p.stderr)
    ok(after <= 1024 and after < before, "gestionale_shake_counts",
       p.stderr)
    exe_full = tmp / "gestionale_full.exe"
    times_full = []
    for _ in range(3):
        p2, dt = emit(unified, src, exe_full, {"NOD3_NO_TREE_SHAKE": "1"})
        assert p2.returncode == 0, f"gestionale no-shake emit: {p2.stderr}"
        times_full.append(dt)
    print(f"INFO gestionale functions {before}->{after} "
          f"literals {lit_before}->{lit_after} "
          f"exe shake {exe.stat().st_size} B "
          f"no-shake {exe_full.stat().st_size} B "
          f"compile median shake {statistics.median(times):.3f}s "
          f"no-shake {statistics.median(times_full):.3f}s")

    general_cc = build_general_compiler(tmp)
    general_exe = general_build(general_cc, tmp, src, "gestionale_general")

    dati = ROOT / "bench/maturita/dati"
    seed_files = {}
    for name in ("prodotti.csv", "clienti.json", "ordini.json",
                 "prodotti_invalidi.csv", "ordini_invalidi.json"):
        seed_files[f"bench/maturita/dati/{name}"] = (dati / name).read_bytes()
    dirs = ["bench", "bench/maturita", "bench/maturita/dati",
            "bench/maturita/lavoro"]
    stato = "bench/maturita/lavoro/stato.json"
    scenarios = [
        ["aiuto"],
        ["autotest"],
        ["importa", "--prodotti", "bench/maturita/dati/prodotti.csv",
         "--clienti", "bench/maturita/dati/clienti.json",
         "--ordini", "bench/maturita/dati/ordini.json",
         "--stato", stato],
        ["report", "--stato", stato],
        ["elenco", "--stato", stato],
        ["ordini", "--stato", stato],
        ["fattura", "--stato", stato, "--ordine", "O3"],
        ["evadi", "--stato", stato, "--ordine", "O3", "--simula"],
        ["valida", "--stato", stato],
        ["stats", "--stato", stato],
        ["export", "--stato", stato,
         "--out", "bench/maturita/lavoro/export.csv"],
        ["comando-inesistente"],
    ]

    # General side in a mirrored work tree
    work = tmp / "general_work"
    for d in dirs:
        (work / d).mkdir(parents=True, exist_ok=True)
    for name, content in seed_files.items():
        (work / name).write_bytes(content)

    emu_files = dict(seed_files)
    for args in scenarios:
        label = "gestionale_" + args[0]
        gen = subprocess.run([str(general_exe), *args], cwd=work,
                             capture_output=True, timeout=300)
        gen_files = {str(q.relative_to(work)): q.read_bytes()
                     for q in sorted(work.rglob("*")) if q.is_file()}
        t0 = time.perf_counter()
        code, out, err, emu_files = run_emu(
            exe, args=args, files=emu_files, dirs=dirs)
        dt = time.perf_counter() - t0
        ok(code == gen.returncode, f"{label}_exit",
           f"general={gen.returncode} emu={code} err={err!r}")
        ok(out == gen.stdout, f"{label}_stdout",
           f"general={gen.stdout[:400]!r} emu={out[:400]!r}")
        ok(emu_files == gen_files, f"{label}_files",
           f"only-general={sorted(set(gen_files)-set(emu_files))} "
           f"only-emu={sorted(set(emu_files)-set(gen_files))} "
           f"diff={[k for k in gen_files if k in emu_files and gen_files[k] != emu_files[k]]}")
        print(f"INFO {label} emu {dt:.1f}s stdout {len(out)} B "
              f"exit {code}")


def main():
    skip_gestionale = "--skip-gestionale" in sys.argv
    asan = "--asan" in sys.argv
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        unified = build_unified(tmp)
        test_probes(unified, tmp)
        if asan:
            unified_asan = build_unified(tmp, asan=True)
            src = ROOT / "bench/maturita/gestionale.n3"
            p, _ = emit(unified_asan, src, tmp / "gestionale_asan.exe",
                        {"NOD3_TREE_SHAKE_REPORT": "1"})
            ok(p.returncode == 0, "asan_gestionale_emit", p.stderr[-2000:])
            s = tmp / "chain400.n3"
            p, _ = emit(unified_asan, s, tmp / "chain400_asan.exe")
            ok(p.returncode == 0, "asan_chain400_emit", p.stderr[-2000:])
        if not skip_gestionale:
            test_gestionale(unified, tmp)
    print(f"ALL PASS ({PASS} checks)")


if __name__ == "__main__":
    main()
