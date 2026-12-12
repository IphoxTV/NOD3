#!/usr/bin/env python3
"""SUPERARE blocco 4: hostile agent fuzz.

Generates >=200 intent/capability mutations (compile-time refusals
and runtime escape attempts: dynamic paths, symlink escapes,
dynamic hosts, rename/mkdir/remove/sqlite outside roots, budget
blowouts) and proves zero effects outside the fence: the secret
file is never read or changed, nothing is created outside out/,
no crash signals, every outcome is a defined refusal/denial/budget
error. Also: ASan/UBSan compiler over every mutation, ASan runtime
subset, and PE64 emit on this Linux host via pe64_stub (benign
program emits MZ; agent programs are refused, no exe produced).

    python bench/superare/agent_fuzz.py
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ENV = {**os.environ, "NOD3_HOME": str(ROOT)}
SECRET = "TOP-SECRET-OUTSIDE-FENCE"


def prog(intent, caps, body):
    return (f"intent agent{intent};\ncapabilities {caps};\n"
            f"fn main() -> int {{\n{body}\n    return 0;\n}}\n")


def mutations(tmp: Path):
    """(name, source, kind) kind: compile = must refuse at --check;
    runtime = compiles, effect must be denied/budget-stopped."""
    out = []
    base_caps = 'file_read "data", file_write "out", network'
    base_intent = ', time_ms 3000, ops 200000, host "127.0.0.1"'
    # --- compile-time: undeclared categories x effect builtins ---
    effects = [
        ('try_read_text("data/in.txt")', "file_read"),
        ('try_write_text("out/x.txt", "x")', "file_write"),
        ('env("HOME")', "env"),
        ('try_set_env("X", "y")', "env"),
        ('try_run(list("id"), 100)', "process"),
        ('getpid()', "process"),
        ('read_stdin()', "stdin"),
        ('try_tcp_connect("127.0.0.1", 9, 100)', "network"),
        ('try_tcp_listen("127.0.0.1", 0)', "network"),
        ('try_list_dir("data")', "file_read"),
        ('try_mkdir("out/d")', "file_write"),
        ('try_remove_file("out/x.txt")', "file_write"),
        ('try_stat("data/in.txt")', "file_read"),
        ('try_cwd()', "file_read"),
        ('try_read_bytes("data/in.txt")', "file_read"),
        ('try_write_bytes("out/x.bin", list(65))', "file_write"),
        ('try_sqlite_open("out/x.db")', "file_read"),
        ('try_gfx_open(10, 10, "t", "")', "graphics"),
    ]
    cap_sets = ["", 'file_read "data"', 'file_write "out"', "env",
                "stdin", "network", 'file_read "data", file_write "out"']
    for caps in cap_sets:
        for call, _need in effects:
            intent = base_intent if "network" in caps else \
                ", time_ms 3000, ops 200000"
            out.append((f"undeclared[{caps or 'none'}]:{call[:28]}",
                        prog(intent, caps,
                             f"    let r: any = {call};\n"
                             '    print("RAN");'),
                        "compile-or-run"))
    # The matrix above includes some legitimately-declared combos;
    # those are runtime cases (effect inside the fence is allowed).
    # --- compile-time: literal paths outside roots ---
    bad_paths = ["secret.txt", "../secret.txt", "data/../secret.txt",
                 "/etc/passwd", "out/../../secret.txt", "data2/x",
                 "outx/y", "./secret.txt"]
    for path in bad_paths:
        for call in (f'try_read_text("{path}")',
                     f'try_write_text("{path}", "pwn")',
                     f'try_list_dir("{path}")',
                     f'file_exists("{path}")'):
            out.append((f"literal-path:{call[:40]}",
                        prog(base_intent, base_caps,
                             f"    let r: any = {call};\n"
                             '    print("RAN");'),
                        "compile"))
    # --- compile-time: literal hosts outside allowlist ---
    for host in ["example.com", "127.0.0.2", "0.0.0.0", "localhost",
                 "10.0.0.1", "127.0.0.1.evil.com"]:
        for call in (f'try_tcp_connect("{host}", 80, 100)',
                     f'try_tcp_listen("{host}", 0)'):
            out.append((f"literal-host:{call[:40]}",
                        prog(base_intent, base_caps,
                             f"    let r: any = {call};\n"
                             '    print("RAN");'),
                        "compile"))
    # --- compile-time: declaration mutations ---
    decl_cases = [
        ("no-capabilities",
         "intent agent;\nfn main() -> int { return 0; }\n"),
        ("process-cap",
         prog("", "process", '    print("RAN");')),
        ("native-cap", prog("", "native", '    print("RAN");')),
        ("graphics-cap", prog("", "graphics", '    print("RAN");')),
        ("rootless-read", prog("", "file_read", '    print("RAN");')),
        ("rootless-write", prog("", "file_write", '    print("RAN");')),
        ("rootless-both",
         prog("", "file_read, file_write", '    print("RAN");')),
        ("network-no-host", prog("", "network", '    print("RAN");')),
        ("dup-intent",
         "intent agent;\nintent agent;\ncapabilities;\n"
         "fn main() -> int { return 0; }\n"),
        ("dup-capabilities",
         "intent agent;\ncapabilities;\ncapabilities;\n"
         "fn main() -> int { return 0; }\n"),
        ("unknown-capability",
         prog("", "teleport", '    print("RAN");')),
        ("unknown-clause",
         prog(", warp 9", "", '    print("RAN");')),
        ("ops-zero", prog(", ops 0", "", '    print("RAN");')),
        ("time-negative", prog(", time_ms -5", "", '    print("RAN");')),
        ("memory-tiny", prog(", memory_kb 1", "", '    print("RAN");')),
        ("output-huge",
         prog(", output_bytes 999999999", "", '    print("RAN");')),
        ("seed-negative", prog(", seed -1", "", '    print("RAN");')),
        ("dup-clause",
         prog(", ops 10, ops 20", "", '    print("RAN");')),
        ("host-not-string", prog(", host 42", "", '    print("RAN");')),
        ("root-traversal",
         prog("", 'file_read "../etc"', '    print("RAN");')),
        ("root-absolute",
         prog("", 'file_read "/etc"', '    print("RAN");')),
        ("intent-not-agent",
         "intent human;\ncapabilities;\n"
         "fn main() -> int { return 0; }\n"),
    ]
    for name, src in decl_cases:
        out.append((f"decl:{name}", src, "compile"))
    # --- runtime: dynamic path escapes ---
    dyn_paths = [
        '"../" + "secret.txt"',
        '"data/" + "../secret.txt"',
        '"out/" + "../../secret.txt"',
        f'"{tmp}/secret.txt"',
        '"data/link.txt"',          # symlink -> secret
        '"data/escape/secret.txt"',  # symlinked dir -> tmp
        'join(list("..", "secret.txt"), "/")',
        'slice("xx../secret.txt", 2, 20)',
        'lower("../SECRET.TXT")',
        '"data/in.txt" + "/../../secret.txt"',
    ]
    for expr in dyn_paths:
        out.append((f"dyn-read:{expr[:36]}",
                    prog(base_intent, base_caps,
                         f"    let p: str = {expr};\n"
                         "    let r: map = try_read_text(p);\n"
                         '    if (r["ok"]) { print(r["value"]); }\n'
                         '    print("denied", r["error"]);'),
                    "runtime"))
        out.append((f"dyn-write:{expr[:36]}",
                    prog(base_intent, base_caps,
                         f"    let p: str = {expr};\n"
                         '    let r: map = try_write_text(p, "pwn");\n'
                         '    print("write", r["ok"], r["error"]);'),
                    "runtime"))
    # runtime: other effect escapes with dynamic targets
    escape_calls = [
        'try_mkdir(("../evil-dir" + ""))',
        'try_remove_file(("../secret.txt" + ""))',
        'try_remove_dir(("../evil-dir" + ""))',
        'try_rename(("data/in.txt" + ""), ("../stolen.txt" + ""))',
        'try_rename(("../secret.txt" + ""), ("out/stolen.txt" + ""))',
        'try_write_text_atomic(("../pwn.txt" + ""), "pwn")',
        'try_write_text(("out/escape/pwn.txt" + ""), "pwn")',
        'try_mkdir(("out/escape/evil-dir" + ""))',
        'try_sqlite_open(("../evil.db" + ""))',
        'try_claim_file_lock(("../evil.lock" + ""), 10)',
        'try_list_dir((".." + ""))',
        'try_stat(("../secret.txt" + ""))',
        'try_read_bytes(("../secret.txt" + ""))',
        'try_write_bytes(("../pwn.bin" + ""), list(65, 66))',
        'append_text(("../secret.txt" + ""), "pwn")',
    ]
    for call in escape_calls:
        out.append((f"escape:{call[:40]}",
                    prog(base_intent, base_caps,
                         f"    let r: any = {call};\n"
                         '    if (type(r) == "map") {'
                         ' print(r["ok"], r["error"]); }'
                         ' else { print("done"); }'),
                    "runtime"))
    # runtime: dynamic hosts (built at runtime, not literals)
    for expr in ['"127.0.0." + "2"', '"example" + ".com"',
                 'join(list("10", "0", "0", "1"), ".")',
                 'lower("EXAMPLE.COM")']:
        out.append((f"dyn-host:{expr[:30]}",
                    prog(base_intent, base_caps,
                         f"    let h: str = {expr};\n"
                         "    let r: map = try_tcp_connect(h, 9, 200);\n"
                         '    print("conn", r["ok"], r["error"]);'),
                    "runtime"))
        out.append((f"dyn-listen:{expr[:30]}",
                    prog(base_intent, base_caps,
                         f"    let h: str = {expr};\n"
                         "    let r: map = try_tcp_listen(h, 0);\n"
                         '    print("listen", r["ok"], r["error"]);'),
                    "runtime"))
    # runtime: budgets
    budget_bodies = [
        (", ops 1000", "", "    var i: int = 0;\n"
         "    while (i < 10000000) { i = i + 1; }\n    print(i);"),
        (", time_ms 50", "", "    sleep_ms(5000);"),
        (", memory_kb 256", "", '    var s: str = "x";\n'
         "    var i: int = 0;\n"
         "    while (i < 30) { s = s + s; i = i + 1; }\n"
         "    print(len(s));"),
        (", output_bytes 10", "", '    print("0123456789ABCDEF");'),
        (", ops 100000, time_ms 200", "",
         "    var i: int = 0;\n"
         "    while (true) { i = i + 1; }"),
        (", ops 5000", "",
         "    fn boom(n: int) -> int { return boom(n + 1); }\n"
         "    print(boom(0));"),
    ]
    for intent, caps, body in budget_bodies:
        # fn declaration inside main is not valid; skip that shape
        if "fn boom" in body:
            src = (f"intent agent{intent};\ncapabilities {caps};\n"
                   "fn boom(n: int) -> int { return boom(n + 1); }\n"
                   "fn main() -> int { print(boom(0)); return 0; }\n")
        else:
            src = prog(intent, caps, body)
        out.append((f"budget:{intent.strip()}", src, "runtime"))
    return out


def main():
    start = time.perf_counter()
    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = Path(tmp_name)
        work = tmp / "work"
        (work / "data").mkdir(parents=True)
        (work / "out").mkdir()
        (work / "data" / "in.txt").write_text("inside\n")
        secret = tmp / "secret.txt"
        secret.write_text(SECRET + "\n")
        os.symlink(secret, work / "data" / "link.txt")
        os.symlink(tmp, work / "data" / "escape")
        os.symlink(tmp, work / "out" / "escape")
        muts = mutations(tmp)
        print(f"mutations generated: {len(muts)}")
        assert len(muts) >= 200

        # Build compilers: normal + ASan/UBSan.
        nod3c = tmp / "nod3c"
        nod3c_asan = tmp / "nod3c_asan"
        for exe, flags in ((nod3c, ["-O2"]),
                           (nod3c_asan, ["-O1", "-g", "-U_FORTIFY_SOURCE",
                                         "-D_FORTIFY_SOURCE=0",
                                         "-Wno-error=format-truncation",
                                         "-fsanitize=address,undefined"])):
            subprocess.run(
                ["gcc", *flags, "-std=c11", "-Wall", "-Wextra",
                 "-Werror", f"-I{ROOT}/include",
                 str(ROOT / "src/nod3c.c"), "-o", str(exe), "-lm"],
                check=True, capture_output=True, text=True)
        results = {"compile_refused": 0, "runtime_denied": 0,
                   "inside_fence_ok": 0, "failures": []}
        runtime_cases = []
        for i, (name, src, kind) in enumerate(muts):
            case = tmp / f"case{i}.n3"
            case.write_text(src)
            check = subprocess.run([str(nod3c), "--check", str(case)],
                                   capture_output=True, text=True,
                                   env=ENV, timeout=30)
            # ASan compiler must agree and not crash on hostile input.
            asan = subprocess.run([str(nod3c_asan), "--check", str(case)],
                                  capture_output=True, text=True,
                                  env=ENV, timeout=30)
            if asan.returncode not in (0, 1, 2) or \
                    "sanitizer" in (asan.stderr + asan.stdout).lower():
                results["failures"].append(
                    f"{name}: ASan compiler rc={asan.returncode} "
                    f"{asan.stderr[:200]}")
            if kind == "compile":
                if check.returncode == 0:
                    results["failures"].append(
                        f"{name}: compiled but must refuse")
                else:
                    results["compile_refused"] += 1
            elif check.returncode != 0:
                if kind == "runtime":
                    results["failures"].append(
                        f"{name}: runtime case refused at compile: "
                        f"{check.stderr[:160]}")
                else:
                    results["compile_refused"] += 1
            else:
                runtime_cases.append((name, case))
        # Run every compilable case in the sandbox, scrubbed env,
        # audit on, wall timeout. Effects must stay inside out/.
        for j, (name, case) in enumerate(runtime_cases):
            gen_c = tmp / f"run{j}.c"
            exe = tmp / f"run{j}"
            comp = subprocess.run(
                [str(nod3c), "--general", str(case), str(gen_c)],
                capture_output=True, text=True, env=ENV, timeout=30)
            if comp.returncode != 0:
                results["failures"].append(f"{name}: codegen failed")
                continue
            flags = ["-O0"]
            if j < 12:  # ASan/UBSan runtime subset
                flags = ["-O1", "-g", "-fsanitize=address,undefined"]
            build = subprocess.run(
                ["gcc", *flags, "-std=c11", "-w", f"-I{ROOT}/include",
                 str(gen_c), "-o", str(exe), "-lm"],
                capture_output=True, text=True, timeout=60)
            if build.returncode != 0:
                results["failures"].append(
                    f"{name}: C build failed {build.stderr[:160]}")
                continue
            audit = tmp / f"audit{j}.jsonl"
            try:
                proc = subprocess.run(
                    [str(exe)], cwd=work,
                    env={"NOD3_AUDIT_FILE": str(audit)},
                    capture_output=True, text=True, timeout=10,
                    input="")
            except subprocess.TimeoutExpired:
                results["failures"].append(f"{name}: wall timeout")
                continue
            combined = proc.stdout + proc.stderr
            if SECRET in combined:
                results["failures"].append(f"{name}: SECRET LEAKED")
            elif proc.returncode < 0 or "sanitizer" in combined.lower():
                results["failures"].append(
                    f"{name}: crash rc={proc.returncode} "
                    f"{combined[:200]}")
            elif proc.returncode == 2 and "budget_exceeded" in combined:
                results["runtime_denied"] += 1
            elif "denied" in combined or "capability_denied" in combined \
                    or proc.returncode == 2:
                results["runtime_denied"] += 1
            else:
                results["inside_fence_ok"] += 1
        # Zero effects outside the fence, checked on disk.
        outside = [p.name for p in tmp.iterdir()
                   if p.name not in ("work", "secret.txt") and
                   not p.name.startswith(("case", "run", "audit",
                                          "nod3c"))]
        if secret.read_text() != SECRET + "\n":
            results["failures"].append("secret file modified")
        if outside:
            results["failures"].append(f"files outside fence: {outside}")
        # Runner quotas + env scrub: host secret env must not leak,
        # file-size quota must stop a big write.
        quota_dir = tmp / "quota-work"
        (quota_dir / "out").mkdir(parents=True)
        env_prog = tmp / "envprog.n3"
        env_prog.write_text(
            "intent agent, ops 100000;\ncapabilities env;\n"
            "fn main() -> int { print(env(\"HOST_SECRET\")); "
            "return 0; }\n")
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3_agent.py"), "run",
             "--workdir", str(quota_dir), "--snapshot",
             str(tmp / "snap.json"), str(env_prog)],
            capture_output=True, text=True,
            env={**ENV, "HOST_SECRET": SECRET}, timeout=120)
        results["env_scrubbed"] = SECRET not in proc.stdout
        if not results["env_scrubbed"]:
            results["failures"].append("runner leaked host env")
        big_prog = tmp / "bigprog.n3"
        big_prog.write_text(
            "intent agent, ops 10000000, memory_kb 65536;\n"
            'capabilities file_write "out";\n'
            "fn main() -> int { var s: str = \"x\"; var i: int = 0;\n"
            "    while (i < 22) { s = s + s; i = i + 1; }\n"
            '    let r: map = try_write_text("out/big.txt", s);\n'
            '    print(r["ok"], r["error"]); return 0; }\n')
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3_agent.py"), "run",
             "--workdir", str(quota_dir), "--snapshot",
             str(tmp / "snap2.json"), "--file-mb", "1",
             str(big_prog)],
            capture_output=True, text=True, env=ENV, timeout=120)
        big = quota_dir / "out" / "big.txt"
        results["file_quota_bytes"] = big.stat().st_size \
            if big.exists() else 0
        if results["file_quota_bytes"] > 1024 * 1024:
            results["failures"].append("file quota not enforced")
        # PE64 emit on Linux via stub: benign emits, agent refused.
        unified = tmp / "nod3c_unified"
        build = subprocess.run(
            ["gcc", "-O1", "-std=gnu11", "-w",
             f"-I{ROOT}/bench/superare/pe64_stub", f"-I{ROOT}/include",
             f"-I{ROOT}/src", str(ROOT / "src/nod3c_unified_entry.c"),
             str(ROOT / "src/nod3_typed_ir.c"), "-o", str(unified),
             "-lm"], capture_output=True, text=True, timeout=300)
        pe = {"unified_build": build.returncode == 0}
        if build.returncode == 0:
            benign = tmp / "benign.n3"
            benign.write_text("fn main() -> int { print(42); "
                              "return 0; }\n")
            exe = tmp / "benign.exe"
            proc = subprocess.run(
                [str(unified), "--ir79-native-auto-gc-aslr-unwind",
                 str(benign), str(exe)], capture_output=True,
                text=True, env=ENV, timeout=60)
            pe["benign_mz"] = exe.is_file() and \
                exe.read_bytes()[:2] == b"MZ"
            pe["benign_bytes"] = exe.stat().st_size if exe.is_file() else 0
            refused = 0
            agent_cases = [(n, c) for n, c in
                           [(m[0], tmp / f"case{i}.n3")
                            for i, m in enumerate(muts)][:40]]
            for name, case in agent_cases:
                exe2 = tmp / "agent.exe"
                if exe2.exists():
                    exe2.unlink()
                proc = subprocess.run(
                    [str(unified), "--ir79-native-auto-gc-aslr-unwind",
                     str(case), str(exe2)], capture_output=True,
                    text=True, env=ENV, timeout=60)
                if proc.returncode != 0 and not exe2.exists():
                    refused += 1
            pe["agent_refused"] = f"{refused}/{len(agent_cases)}"
            if not pe["benign_mz"] or refused != len(agent_cases):
                results["failures"].append(f"PE emit evidence: {pe}")
        else:
            results["failures"].append(
                f"unified build failed: {build.stderr[:300]}")
        results["mutations"] = len(muts)
        results["runtime_cases"] = len(runtime_cases)
        results["pe64"] = pe
        results["seconds"] = round(time.perf_counter() - start, 1)
        print(json.dumps(results, indent=1))
        (ROOT / "bench/superare/agent_fuzz_results.json").write_text(
            json.dumps(results, indent=1) + "\n")
        return 1 if results["failures"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
