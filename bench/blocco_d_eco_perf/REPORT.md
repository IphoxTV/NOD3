# Blocco D: ecosistema registro self-hosted + prestazioni

Measured 2026-12-13 on the shared VM (4 vCPU visible, other agents
running, load 2-5): absolute times are inflated, contenders were
interleaved round-robin and the headline is the best round's
minimum. Reproduce:

- `python3 bench/blocco_d_eco_perf/bench.py --rounds 3 --big`
  (fib/closure attribution, matmul vs local BLAS, compile time;
  raw numbers in `results.json`)
- `python3 bench/blocco_d_eco_perf/registry_bench.py`
  (synthetic 60-package signed registry over loopback HTTP)

## Registry: selective install + client config

Before this block, installing one package from a self-hosted
registry downloaded and verified **every** archive in it, verified
search did the same, and every client command repeated
`--registry URL --key FILE.pub` (credential in `--token`/env).

Now: the client verifies the signed index (signature + hash graph)
first, resolves against index metadata, downloads/verifies exactly
the chosen closure; search/list/info answer from the verified
index alone; `registry verify` remains the full-archive audit
(publish/export/serve `--key` also verify everything). A tampered
archive inside the closure refuses the install; one outside it
neither blocks nor is blessed - it is never downloaded, and the
full audit still refuses it (tested). `registry use URL --key
FILE.pub` records `{registry, key}` in `.nod3/registry.json` once
(credential never stored, config containing one refused, silent
retarget refused, precedence flag > env > config, write commands
never read the client config); `registry fingerprint` + the serve
banner print the Ed25519 public-key SHA256 for out-of-band
comparison. CLI startup also dropped (lazy `http.server`/
`urllib.request` imports: `nod3pkg --help` min 210 -> 147 ms under
load; the rest is Python/site/argparse).

Synthetic registry, 60 packages, index 31,545 B, archives
988,290 B total, chosen archive 16,469 B:

| Operation | min | median |
|---|---|---|
| search HTTP (index only) | 213 ms | 222 ms |
| install 1 HTTP (selective) | 251 ms | 260 ms |
| verify HTTP (full audit) | 2,489 ms | 3,221 ms |
| install 1 local (selective) | 247 ms | 264 ms |
| verify local (full audit) | 184 ms | 226 ms |

Attribution: selective install is ~10x the full-audit HTTP verify
that the old install path effectively paid (download-all +
verify-all + install); its remaining ~250 ms floor is mostly
Python CLI startup + Ed25519 verification via the openssl CLI,
not registry work (local selective install is the same). Publish
still re-verifies the whole registry before re-signing: first add
209 ms, 60th add 282 ms at this scale - declared, grows with
registry size. Boundary unchanged: no public registry, no
accounts, publish local only, plain HTTP for trusted LANs (TLS
reverse proxy otherwise), no rate limiting.

## fib / closure / matmul / compile time

Two full runs (load ~2.8 and ~3.9); ranges below span both, the
cleaner run is quoted for the attribution ladder. `results.json`
holds the second run verbatim.

### fib(28), process wall, startup included

| Contender | empty main | fib(28) |
|---|---|---|
| NOD3 | 0.8-1.2 ms | 2.8-3.2 ms |
| C -O2 | 0.7-0.8 ms | 1.6-2.4 ms |
| Python 3 | 26-29 ms | 80-142 ms |
| Node | 83-179 ms | 87-220 ms |

Attribution: startup is C-class; the compute gap vs C is ~1 ms
over ~1.03M recursive calls (~1 ns/call) - the native-signature
frame (name/file/line stores + depth), the statement tick and
checked int64 add/sub that C does not have. Those are semantics
(error traces, recursion limit, overflow refusal), not waste;
removing them would change the language, so this is the declared
boundary. NOD3 is close to C, not faster than C, ~30-45x Python.

### Closure counter, 5M calls, attribution ladder (cleaner run)

| Shape | min | per call |
|---|---|---|
| direct typed fn (native signature) | 8 ms | ~2 ns |
| lambda, no capture | 364 ms | ~73 ns |
| lambda, let capture (read) | 346 ms | ~69 ns |
| lambda, var capture (read) | 480 ms | ~96 ns |
| lambda, var capture (read/write) | 627 ms | ~125 ns |
| Python closure | 970 ms | ~194 ns |
| Node closure | 142 ms | ~28 ns |
| C function pointer (floor, no capture) | 16 ms | ~3 ns |

Reading: the boxed indirect call itself (dispatch frame + lambda
frame, GC roots, statement ticks, fn id/env checks, boxed
argument/result) is ~70 ns of the ~125 ns; the shared cell read
adds ~27 ns, the write + typed check ~29 ns. This block removed
the cold `n3g_check_value` strcmp dispatch on captured writes
(direct typed check, no type-string temporary), the generic
get/set index path for closure cells (scalar-index forms with
identical errors), and the double frame write on boxed entry
(fused enter+roots). Interleaved A/B under load before/after the
first two: 891 -> 804 ms min; the ladder above is after all
three. What remains architectural: a different capture/call
representation in both backends (General + PE64), not done here.
Honest boundary: ~1.5x faster than Python closures, ~4x slower
than Node's JIT on this shape. No number here says "closures are
fast".

### Matmul f64 vs the BLAS actually installed

Local BLAS is the system reference (netlib) BLAS (`libblas.so.3`,
numpy 1.26.4 links it, single-threaded) - not OpenBLAS/MKL.
c[0][0] cross-checked identical at every size.

| n | NOD3 t=1 | NOD3 t=4 | numpy @ | cblas direct |
|---|---|---|---|---|
| 128 | 0.88 ms / 4.7 GFLOPS | 0.38-0.53 ms | 1.15 ms | 1.13 ms |
| 256 | 1.25 ms / 27 GFLOPS | 0.56-0.85 ms | 11.9-12.0 ms | 11.8-12.1 ms |
| 512 | 8.1-8.3 ms / 32-33 GFLOPS | 3.4 ms / 78 GFLOPS | 88-113 ms | 91-115 ms |
| 1024 | 59-86 ms / 25-37 GFLOPS | 21-22 ms / ~100 GFLOPS | 679-693 ms | 680-774 ms |

Even at 128 (overhead-dominated) the packed kernel beats the
reference BLAS; at 512+ it is ~11x single-threaded vs numpy.
This proves the kernel is real; it says nothing about a tuned
BLAS, which is not installed here and would be expected to reach
far higher GFLOPS and win. No such number is claimed.

### Compile time

| Row | min (two runs) |
|---|---|
| nod3c --general (emit C only) | 2.4-2.6 ms |
| nod3 check --no-cache | 95-137 ms |
| nod3 build cache-hit | 94-104 ms |
| nod3 build --no-cache, PCH warm | 543-632 ms |
| nod3 build --no-cache, NOD3_NO_PCH=1 | 751-1,003 ms |
| nod3 build --opt1 --no-cache | 747-834 ms |
| gcc -O2 on NOD3-generated C | 570-656 ms |
| gcc -O2 equivalent fib.c | 117-161 ms |
| gcc -O0 equivalent fib.c | 48-90 ms |
| 300-function program: nod3 build / check / gcc -O2 C | 1.8-3.3 s / 118-315 ms / 99-300 ms |

Attribution: the NOD3 frontend is milliseconds; compile time is
gcc -O2 optimising the ~200 KB runtime header in every TU, plus
~90-100 ms of Python runner startup (check/cache-hit rows).
Found by this attribution: the PCH silently never engaged for
the default `cc` on Ubuntu (`cc --version` contains neither
"gcc" nor "gnu", so family detection returned None) - fixed by
probing `cc -v`; PCH now saves ~210-370 ms per cold build
(interleaved targeted run: 543 vs 751 ms). `-Wall -Wextra` on the
generated TU costs ~140-160 ms plain, ~20 ms with PCH; kept
(warnings on generated code are compiler-bug signal, and the PCH
absorbs most of it). `--opt1` compiles faster and stays opt-in
(tight numeric loops ~2x slower, measured in earlier blocks).
Boundary: cold build is ~0.55-0.65 s for a hello-class program
vs ~0.12-0.16 s for hand-written C - the runtime-header TU model
is the price; cache-hit builds and check are ~0.1 s, emit is
~2.5 ms.
