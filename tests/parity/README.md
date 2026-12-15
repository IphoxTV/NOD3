# Parity corpus: General C11 vs PE64 IR79

Differential test for the contract in [`docs/TARGETS.md`](../../docs/TARGETS.md):
same program, both backends, compare stdout (CRLF-normalized), exit code
and declared output files. Error text is not compared.

## Run locally (any OS)

```sh
python3 tests/parity/run_parity.py            # table + summary
python3 tests/parity/run_parity.py --json report.json
```

The General side always runs: it builds `build_general/nod3c` if missing
(compiler from `$CC`, else cc/gcc/clang/cl), compiles each case with
`nod3c --general`, builds the C11 with the system compiler and executes
it in an isolated temp dir with the case's fixtures/stdin/args/env.

The native side needs Windows (PE64 executables must actually run) and
the unified compiler. Without them every case reports
`native=SKIPPED` — skipped is never counted as PASS, and the summary
says so. Exit code is non-zero iff General mismatches the manifest or
the native side ran and an undeclared divergence appeared.

## Run in CI (Windows job)

```bat
tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat
set NOD3_UNIFIED=build_general\unified\nod3c_unified.exe
python tests\parity\run_parity.py --json parity-report.json
```

(That is where `tools/legacy-windows/BUILD_NOD3_UNIFIED_WINDOWS.bat` leaves it, and the
harness default, so the env var can actually be omitted.)
Per case the harness compiles the native side with the official IR79
profile, exactly:

```bat
nod3c_unified --ir79-native-auto-gc-aslr-unwind source.n3 program.exe
```

then executes `program.exe` in its own temp dir with the same
fixtures/stdin/args/env as the General run and compares.

Note: adding this job means editing `.github/workflows/ci.yml`, which
the automation GitHub integration cannot write (403 on workflow files); it
needs a commit from the maintainer's browser/account, like the initial CI file.

## Corpus layout

- `manifest.json` — one entry per case: `id`, `file` (repo-relative),
  `expected_stdout`, `expected_exit`, `parity`
  (`identical` | `declared_divergence` + `divergence_reason`), optional
  `args`, `stdin`, `env`, `fixtures` (name→content written before run),
  `expected_files` (name→exact content after run), `fixture_server`
  (harness TCP/HTTP server, port via env) and, since M13,
  `fixture_client` (`{port_file, send}`: the program listens on an
  ephemeral port and writes it to `port_file`; the harness connects,
  sends, reads to close, and compares `expected_client_received`).
- `cases/*.n3` — targeted cases written for parity (print single vs
  multi, division/modulo signs, recursion, collections/records,
  split/join empty fields, `try_parse_int`, file round-trip with output
  file check, stdin, dynamic `any`, short-circuit, GC cycles, env,
  Unicode filename, assert failure exit code, container growth,
  closures: let/var capture, counter factory, nested lambdas, loop
  cells, fn in list, top-level reference, arity/non-function errors).
- Reused programs: `examples/general/{records,recursive_and_collection,
  mod_main,graph_bridge}.n3` and LLM-benchmark candidates
  (`bench/llm/candidates/claude-baseline/{02,07,08,10}_*.n3`), so the
  corpus also guards programs that already matter elsewhere.

Expected outputs were verified by executing the General side; the
manifest is the oracle record, General is the reference implementation.

## Adding a case

1. Write the `.n3` (keep within IR79 ceilings in `docs/TARGETS.md` unless the
   case is *about* a ceiling — then it must be `declared_divergence`).
2. Run it through General, confirm the output is what the language
   *should* produce (not just what it does), add the manifest entry.
3. If it is known to differ natively, mark `declared_divergence` with
   the reason; otherwise `identical` and let CI Windows produce the
   verdict. A native FAIL is either a fix or a newly declared
   divergence — never delete the case to go green.
4. Don't print `gc()`/`memory_used()` returns or error text: not parity.
