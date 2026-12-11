# NOD3 targets and parity contract

Status: declared 2026-12-11 (M4, steps 1-3). This document names **one**
reference language and **one** official native profile, so "parity" has a
referent. Everything else is historical or experimental.

## Declared targets

| Target | Role | Entry point |
|---|---|---|
| **General C11** | The language. Reference semantics; portable to Linux/macOS/Windows via any C11 compiler. | `nod3c --general source.n3 program.c`, then `cc program.c` |
| **PE64 IR79** | Official native target: tagged values + auto-GC + ASLR + unwind, direct Win64 PE, no C compiler needed. | `nod3c_unified --ir79-native-auto-gc-aslr-unwind source.n3 program.exe` |
| PE64 IR80 | Experimental: IR79 + strict UTF-8→UTF-16 WinAPI-W file paths. Not the contract until promoted here. | `--ir80-native-unicode-files` |
| Legacy GP36 / IR42 / IR43 / IR74-76 / IR59 | Frozen historical profiles. Byte-identity and old receipts are preserved; new semantics work does **not** go here. | various `--irNN-*` flags |

General and the IR37 native lowering are two body-compilers over a shared
tokenizer/import/signature front-end, so parity is a continuously tested
property, not a structural one. The corpus in `tests/parity/` is that test.

## Definition of parity

For a corpus case, General and IR79 are at parity when all of these match:

1. **stdout**, after CRLF→LF normalization;
2. **exit code** (runtime errors exit 2 on both);
3. **declared output files** (exact bytes, listed in the manifest).

Not part of parity: stderr/error message text, compile-time diagnostic
wording, performance, binary size, GC timing. A case that is known to
differ is marked `declared_divergence` in `tests/parity/manifest.json`
with a reason; it is reported, never silently counted as PASS. Every
other case must match exactly, or the harness fails.

The oracle is the General backend of the **same revision** — no frozen
executables, no historical receipts. (The R2.D 10/10 native gate proved
parity once on a Windows PC, but it depends on `build_general/` artifacts
excluded from the repo, so it is not reproducible from a clean checkout.
This corpus replaces it as the repeatable gate.)

## Limits: General vs IR79

Same language, different ceilings. Exceeding a native ceiling is a
compile-time rejection on IR79, not a semantic difference — but it must
be declared here, not discovered.

| Limit | General C11 | PE64 IR79 |
|---|---|---|
| Functions | 1024 | 32 (unwind profiles) |
| Parameters per function | 24 | 4 |
| Locals per function | 2048 slots | 64 |
| String literals | <1024 bytes each, no declared count cap | 32 slots default (48 with `try_*`, 64 with atomic/lock/graph), 512 bytes each; record labels share the slots |
| Record types × fields | 256 × 24 | bounded by label slots above |
| Graph modules / nodes / inputs | 12 modules | 4 modules, 16 nodes, 4 inputs/seek axes |
| File read / text ops | 4 MiB | **32 KiB** (stdin 1 MiB on both) |
| List / map size | up to ~1M entries | segments of 128 / 32 with checked growth |
| Recursion | explicit cap 256, clean runtime error | no declared cap (Windows stack) |
| Heap budget | 64 MiB | 64 MiB |
| Builtins | 36 | same 36 names known to the IR (recounted M6; earlier "37" here was wrong) |
| Function values / closures | lambda arity <=23, captures <=256 | lambda arity <=3 (env + params <= 4), captures <=256; each lambda/reference + one dispatch counts toward the 32-function ceiling |

## Declared semantic divergences (today)

1. **Unicode filenames (native only).** IR79 rejects non-ASCII paths
   (`invalid_path` for `try_*`). General opens UTF-8 paths on every
   platform (wide `_wfopen`/WinAPI-W on Windows since this batch;
   previously Windows General failed `not_found`, CI run #4). IR80 is
   the native fix. Corpus case: `unicode_filename` (declared).
   Single-arg numeric print is no longer divergent: native `print(x)`
   uses the same exact `%.15g` formatter as multi-arg print
   (corpus case `print_single_multi`, now identical).
2. **args/env encoding.** Native uses Windows ANSI APIs; General sees raw
   argv/getenv bytes. ASCII values agree (corpus case `env_lookup`,
   `llm_cli_args`); non-ASCII is divergence class 2.
3. **GC triggering.** General auto-collects at a threshold and on `gc()`;
   IR79 auto-GC runs only at verified safepoints. Observable only via
   `gc()`/`memory_used()` return values and timing — corpus cases must
   not print them.
4. **Graph seek precision.** Seek is a sampled search, not a proven
   optimum; the returned coordinate may differ in last digits between
   backends (General currently prints `4.99999996` for the parabola
   example). Corpus case `example_graph_bridge` is kept `identical` so
   CI produces evidence either way.
5. **Legacy division.** The frozen legacy profile does exact integer
   division; General and tagged IR79 do IEEE-754 `/`. Only a divergence
   if someone uses a frozen profile as if it were the target.

## What parity is NOT

Passing this corpus does not qualify: GC root completeness, ABI/SEH
unwind on all paths, ASLR/PE hardening, clean-Windows acceptance, or the
1.0 release. Those remain separate NO-GO gates
(`NOD3_1_0_RELEASE_GATES.md`, `PROJECT_CURRENT_STATUS.md`). M4 closes
when the corpus runs green on both backends in CI with only declared
divergences — nothing more is claimed.

## Known doc debt

- Builtin count recounted in M6 (`tests/check_consistency.py`): 36 names
  in General, IR37 and LLM_SPEC alike. An earlier draft of this file
  claimed 37; the unified help "36/36" was right all along.
- README/STATUS still describe IR79 as "opt-in experimental"; promoting
  it to official target here should be reflected there when M4 closes.
