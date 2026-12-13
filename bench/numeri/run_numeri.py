#!/usr/bin/env python3
"""Numeri correnti NOD3, riproducibili da un clone pulito.

    python3 bench/numeri/run_numeri.py [--reps N] [--out bench/numeri/results.json]

Misura SOLO cio' che puo' misurare sulla macchina corrente e dichiara
attribuzione e confine di ogni numero (vedi README.md in questa cartella):
- dimensioni spec (byte reali; token = stima ceil(byte/4), NON fatturazione);
- builtin pubblici (conteggio dall'array gp_builtins del frontend General,
  stessa fonte di tests/check_consistency.py);
- casi nel manifest di parita' (conteggio, non esecuzione);
- tempi di processo completo (avvio incluso, mediana) di hello / loop 10M /
  fib(25) per NOD3 (exe General C11 compilato qui), Python, Node e C se
  presenti; bound del loop da argv a runtime per tutti (con bound letterale
  GCC piega il loop C a forma chiusa e la misura non e' un loop);
- dimensione exe hello/loop e tempo di compilazione NOD3->C->exe.

Strumento assente = campo null con motivo, mai un numero inventato.
Nessuna rete, nessun download. I sorgenti di confronto sono generati in
una directory temporanea e cancellati a fine run.
"""
import argparse
import json
import math
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

HELLO_N3 = 'fn main() -> int {\n    print("hello");\n    return 0;\n}\n'
LOOP_N3 = """fn main() -> int {
    let a: list = args();
    let r: map = try_parse_int(get(a, 0));
    var n: int = get(r, "value");
    var totale: int = 0;
    var i: int = 1;
    while (i <= n) {
        totale = totale + i;
        i = i + 1;
    }
    print(totale);
    return 0;
}
"""
FIB_N3 = """fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int {
    print(fib(25));
    return 0;
}
"""
HELLO_PY = 'print("hello")\n'
LOOP_PY = ("import sys\nn = int(sys.argv[1])\nt = 0\n"
           "for i in range(1, n + 1):\n    t += i\nprint(t)\n")
FIB_PY = ("def fib(n):\n    return n if n <= 1 else fib(n - 1) + fib(n - 2)\n"
          "print(fib(25))\n")
HELLO_JS = 'console.log("hello");\n'
LOOP_JS = ("const n = Number(process.argv[2]); let t = 0;\n"
           "for (let i = 1; i <= n; i++) t += i;\nconsole.log(t);\n")
FIB_JS = ("function fib(n) { return n <= 1 ? n : fib(n - 1) + fib(n - 2); }\n"
          "console.log(fib(25));\n")
HELLO_C = '#include <stdio.h>\nint main(void) { puts("hello"); return 0; }\n'
LOOP_C = ("#include <stdio.h>\n#include <stdlib.h>\n"
          "int main(int argc, char **argv) {\n"
          "    long long n = atoll(argv[1]), t = 0;\n"
          "    for (long long i = 1; i <= n; i++) t += i;\n"
          '    printf("%lld\\n", t);\n    return 0;\n}\n')
FIB_C = ("#include <stdio.h>\n"
         "static long long fib(long long n) {\n"
         "    return n <= 1 ? n : fib(n - 1) + fib(n - 2);\n}\n"
         'int main(void) { printf("%lld\\n", fib(25)); return 0; }\n')


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def timed_once(cmd):
    t0 = time.perf_counter()
    r = run(cmd)
    dt = time.perf_counter() - t0
    if r.returncode != 0:
        raise RuntimeError(f"{cmd} exit {r.returncode}: {r.stderr[:200]}")
    return dt, r.stdout.strip()


def summarize(times, out):
    return {"median_s": round(statistics.median(times), 4),
            "min_s": round(min(times), 4), "reps": len(times),
            "stdout": out}


def tool_version(name, cmd):
    if not shutil.which(cmd[0]):
        return None
    r = run(cmd)
    first = (r.stdout or r.stderr).strip().splitlines()
    return first[0] if first else name


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--reps", type=int, default=5)
    ap.add_argument("--out", default=os.path.join(ROOT, "bench", "numeri",
                                                  "results.json"))
    args = ap.parse_args()
    cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc")
    results = {
        "schema": 1,
        "generated": time.strftime("%Y-%m-%d"),
        "environment": {
            "platform": platform.platform(),
            "machine": platform.machine(),
            "python": sys.version.split()[0],
            "node": tool_version("node", ["node", "--version"]),
            "cc": tool_version("cc", [cc, "--version"]) if cc else None,
            "cpu_count": os.cpu_count(),
        },
        "method": {
            "timing": "processo completo, avvio incluso, mediana",
            "loop_bound": "da argv a runtime per ogni linguaggio",
            "tokens": "stima ceil(byte/4), non misura di fatturazione",
            "absent_tool": "null con motivo, nessun numero inventato",
        },
    }

    # --- dimensioni statiche ---
    spec = {}
    for name in ("LLM_SPEC.md", "LLM_SPEC_CORE.md"):
        size = os.path.getsize(os.path.join(ROOT, name))
        spec[name] = {"bytes": size, "tokens_est_byte4": math.ceil(size / 4)}
    results["spec"] = spec

    frontend = open(os.path.join(ROOT, "src", "nod3_general_frontend.h"),
                    encoding="utf-8", errors="replace").read()
    m = re.search(r"gp_builtins\[\]=\{([^}]*)\}", frontend)
    names = re.findall(r'"([^"]+)"', m.group(1)) if m else []
    results["builtins_public"] = {
        "count": len(names),
        "source": "src/nod3_general_frontend.h gp_builtins[] "
                  "(stessa fonte di tests/check_consistency.py)",
    }

    manifest = json.load(open(os.path.join(ROOT, "tests", "parity",
                                           "manifest.json")))
    results["parity_manifest"] = {
        "cases": len(manifest.get("cases", [])),
        "source": "tests/parity/manifest.json (conteggio; esecuzione: "
                  "tests/parity/run_parity.py, PE64 su Windows CI)",
    }

    if not cc:
        results["timings"] = None
        results["timings_absent_reason"] = "nessun compilatore C (CC/cc/gcc)"
        write_out(args.out, results)
        return 0

    with tempfile.TemporaryDirectory(prefix="nod3-numeri-") as td:
        def w(name, text):
            p = os.path.join(td, name)
            open(p, "w").write(text)
            return p

        # Compilatore: riusa build_general/nod3c se presente, altrimenti
        # compila src/nod3c.c qui (clone pulito).
        nod3c = os.path.join(ROOT, "build_general", "nod3c")
        built_here = False
        if not os.path.isfile(nod3c):
            nod3c = os.path.join(td, "nod3c")
            r = run([cc, "-O2", "-std=c11", "-o", nod3c,
                     os.path.join(ROOT, "src", "nod3c.c"), "-lm"])
            if r.returncode != 0:
                raise RuntimeError(f"build nod3c: {r.stderr[:400]}")
            built_here = True
        results["compiler"] = {
            "version": (run([nod3c, "--version"]).stdout.strip()),
            "built_in_this_run": built_here,
        }

        def nod3_exe(name, src):
            n3, c, exe = w(name + ".n3", src), os.path.join(td, name + ".c"), \
                os.path.join(td, name)
            t0 = time.perf_counter()
            r = run([nod3c, "--general", n3, c])
            if r.returncode != 0:
                raise RuntimeError(f"nod3c {name}: {r.stderr[:400]}")
            r = run([cc, "-O2", "-std=c11", "-I" + os.path.join(ROOT, "include"),
                     "-o", exe, c, "-lm"])
            if r.returncode != 0:
                raise RuntimeError(f"cc {name}: {r.stderr[:400]}")
            return exe, round(time.perf_counter() - t0, 4)

        def c_exe(name, src):
            c, exe = w(name + ".c", src), os.path.join(td, name)
            r = run([cc, "-O2", "-std=c11", "-o", exe, c])
            if r.returncode != 0:
                raise RuntimeError(f"cc {name}: {r.stderr[:400]}")
            return exe

        hello_exe, hello_build_s = nod3_exe("hello", HELLO_N3)
        loop_exe, _ = nod3_exe("loop", LOOP_N3)
        fib_exe, _ = nod3_exe("fib", FIB_N3)
        results["nod3_exe"] = {
            "hello_bytes": os.path.getsize(hello_exe),
            "loop_bytes": os.path.getsize(loop_exe),
            "hello_build_s_nod3c_plus_cc_O2": hello_build_s,
            "boundary": "exe General C11 su questa piattaforma; "
                        "dimensione PE64/altri OS non misurata qui",
        }

        n = "10000000"
        langs = {
            "nod3": {"hello": [hello_exe], "loop10m": [loop_exe, n],
                     "fib25": [fib_exe]},
            "python": {"hello": [sys.executable, w("hello.py", HELLO_PY)],
                       "loop10m": [sys.executable, w("loop.py", LOOP_PY), n],
                       "fib25": [sys.executable, w("fib.py", FIB_PY)]},
        }
        if shutil.which("node"):
            langs["node"] = {
                "hello": ["node", w("hello.js", HELLO_JS)],
                "loop10m": ["node", w("loop.js", LOOP_JS), n],
                "fib25": ["node", w("fib.js", FIB_JS)],
            }
        langs["c"] = {"hello": [c_exe("chello", HELLO_C)],
                      "loop10m": [c_exe("cloop", LOOP_C), n],
                      "fib25": [c_exe("cfib", FIB_C)]}

        # Round interleaved: ogni round esegue tutti i linguaggi/casi,
        # cosi' una variazione di carico colpisce tutti allo stesso modo.
        raw = {lang: {case: ([], None) for case in progs}
               for lang, progs in langs.items()}
        load_start = os.getloadavg() if hasattr(os, "getloadavg") else None
        for _ in range(args.reps):
            for lang, progs in langs.items():
                for case, cmd in progs.items():
                    dt, out = timed_once(cmd)
                    raw[lang][case][0].append(dt)
                    raw[lang][case] = (raw[lang][case][0], out)
        load_end = os.getloadavg() if hasattr(os, "getloadavg") else None
        results["environment"]["loadavg_1_5_15_start"] = (
            [round(x, 2) for x in load_start] if load_start else None)
        results["environment"]["loadavg_1_5_15_end"] = (
            [round(x, 2) for x in load_end] if load_end else None)
        if load_start and load_start[0] > (os.cpu_count() or 1):
            results["load_warning"] = (
                "loadavg 1min sopra il numero di CPU: tempi assoluti "
                "gonfiati dal carico concorrente; usare i rapporti "
                "interleaved con cautela e rimisurare a macchina scarica "
                "prima di citare i valori assoluti")
        timings = {lang: {case: summarize(t, o) for case, (t, o) in progs.items()}
                   for lang, progs in raw.items()}
        # Controllo incrociato: stesso stdout per ogni caso.
        for case in ("hello", "loop10m", "fib25"):
            outs = {timings[l][case]["stdout"] for l in timings}
            if len(outs) != 1:
                raise RuntimeError(f"stdout divergenti {case}: {outs}")
        results["timings"] = timings

    write_out(args.out, results)
    print(json.dumps(results, indent=2, ensure_ascii=False))
    return 0


def write_out(path, results):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        json.dump(results, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(f"scritto {path}", file=sys.stderr)


if __name__ == "__main__":
    sys.exit(main())
