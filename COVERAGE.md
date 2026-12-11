# NOD3 coverage matrix — Python zones, declared (M12)

Status: declared 2026-12-11 (M12). This is the honest map of which
"Python zones" NOD3 covers today, which it covers partially, and which
it does not cover at all. It is a coverage declaration, not marketing:
a zone is **covered** only when a user can do the job end-to-end with
the shipped language/stdlib and a test in this repo proves it;
**partial** when the common case works but named limits bite;
**not covered** when there is no supported way; **blocked** when the
interface exists but the implementation is stopped on named external
evidence. Semantics and per-target ceilings are in `TARGETS.md`;
module signatures are in `std/README.md` and `LLM_SPEC.md`.

Evidence shorthand: parity case ids are in `tests/parity/manifest.json`
(General run locally, IR79 run on Windows CI; a case counts as evidence
for both backends only after a green Windows parity run — see
`RELEASE_GATE.md`). "Regression" = `tests/general_regression.py`
(76 checks at M12). Nothing below claims a Windows/CI result that has
not happened yet for M8–M12.

## Matrix

| Zone (Python analogue) | Status | NOD3 surface | Evidence | Limits / what is missing |
|---|---|---|---|---|
| Scripting / automation glue | covered | whole language, `tools/nod3.py run/check` | regression 76/76, parity 53 cases, `std_demo.n3` | No REPL, no `eval`, no dynamic import; compile-then-run only |
| Text processing | covered | builtins `split/join/lower/contains/slice`, `std/text.n3` | parity `strings_split_join`, `string_order`; regression | Byte strings: `len`/`slice` are bytes, `lower` ASCII-only, no Unicode case folding/normalization |
| JSON | covered | `std/json.n3` `parse_json`/`to_json` | parity `std_json`; fuzz input (`tests/fuzz_extended.py`) | Depth ≤64; numbers `%.15g` on write (integers past 15 digits may lose precision); unrepresentable bytes = `unsupported_byte` |
| CSV | covered | `std/csv.n3` `parse_csv`/`to_csv` | parity `std_csv`; fuzz input | RFC 4180 subset; no dialect sniffing, no typed cells (all `str`), ragged rows unchecked |
| Dates / time | partial | `std/datetime.n3`, `now_epoch`, `monotonic`, `sleep_ms` | parity `std_datetime`, `system_env_time` | UTC civil math only: no timezones/DST database, no fractional seconds in ISO parse, years 0000–9999, no leap seconds |
| Regex | partial | `std/regex.n3` | parity `std_regex`; fuzz input | Declared subset: no lazy quantifiers, backreferences, lookahead; byte semantics; step budget → `regex_limit` |
| Hashing / encoding | partial | `std/hash.n3` (SHA-256, FNV-1a), `std/encoding.n3` (base64, hex) | parity `std_hash`, `std_encoding` | SHA-256 pure NOD3 ~0.14 s/KiB (small strings only); no MD5/SHA-1/HMAC/PBKDF2, no URL encoding, no zlib/gzip |
| Filesystem | covered | `try_read_text`/`try_write_text_atomic`/`try_list_dir`/`try_mkdir`/`try_remove_*`/`try_rename`/`try_stat`, `std/path.n3`, `std/fs.n3` glob | parity `file_roundtrip`, `system_fs`, `std_path`, `std_fs_glob` | Text only: no binary I/O, NUL rejected; read cap 4 MiB General / 32 KiB IR79; no recursive walk helper, no permissions/chmod, no symlinks API; native non-ASCII paths rejected (divergence 1) |
| Process / environment | partial | `try_run` (argv, no shell, timeout, captured stdout), `env`/`try_set_env`, `try_cwd`, `getpid`, `exit` | parity `system_run`, `system_env_time`, `system_exit`, `env_lookup` | stdout capture ≤32 KiB, stdin null, stderr inherited (not captured); no pipes, no signals, no background jobs, no shell |
| CLI tools | covered | `args()`, `std/cli.n3` `cli_parse`/`cli_help`, `read_stdin` | parity `llm_cli_args`, `std_cli`, `stdin_echo` | No subcommand framework, no completion generation; option forms are `--name value`, `--name=value`, `--flag`, `--` |
| Networking TCP | partial | `try_tcp_connect/send/recv/close` (client only) | parity `network_errors`, `network_tcp`; `tests/network_integration.py` | No server sockets (no listen/accept), no UDP, no IPv6 literals, payload ≤32 KiB/call, ≤16 connections, DNS bounded by OS resolver |
| HTTP client | partial | `std/http.n3` `http_get`/`http_post` | parity `std_http`; hostile-response integration tests | **http:// only** (see TLS row); body ≤256 KiB, POST body ~32 KiB, redirects ≤5, no cookies/auth helpers, no streaming |
| TLS / HTTPS / crypto | **not covered** | none; `https://` → defined error `https_unsupported` | parity `std_http` (error case); `TARGETS.md` | No TLS, no certificates, no AES/RSA/signatures, no secure random. Deliberate: no home-grown TLS. Blocked on a vetted TLS dependency decision |
| Database (embedded) | partial | `std/db.n3` tabular engine (own `NOD3DB1` format) | parity `std_db`; corruption/injection integration tests | Not SQL, not SQLite-format; ≤64 tables, ≤24 columns, ≤100k rows/table, scalar cells, single process, no indexes/joins; IR79 file ≤32 KiB |
| SQLite | **blocked** | `std/sqlite.n3` declared interface, `sqlite_available()` = false | parity `std_sqlite_stub`; live evidence re-checked by `tests/network_integration.py` | No amalgamation/header in repo, no `sqlite3.h` in build env, no PE64 import surface. Every call returns `sqlite_unavailable` |
| Packages / dependencies | partial | `tools/nod3pkg.py`, `import "pkg:name"`, lockfile + SHA-256 | parity `package_import`; `tests/package_integration.py` 34/34 | Offline only: **no network registry**, no publishing, one version per name per project, no prerelease semver, compiler does not re-verify hashes at import |
| Sandbox / capabilities | partial | `capabilities` declaration, compile-time enforcement, lexical file roots | regression hostile-sandbox checks; parity system/network cases | Opt-in: **no declaration = legacy full access**; roots are lexical (symlinks not resolved); no CPU/memory quotas per program beyond the 64 MiB heap budget; not an OS sandbox |
| Concurrency / async | **not covered** | none | — | No threads, no async/await, no channels, no event loop. Single-threaded; `sleep_ms` blocks. Cooperative lock file only (`try_claim_file_lock`) |
| GUI / desktop apps | **not covered** | none | — | No windowing, widgets, or drawing API on any target |
| Web backend / server | **not covered** | none (no listen/accept) | — | Cannot serve HTTP; no routing, templates, sessions. Client-side HTTP only |
| ML / data science | **not covered** | `std/math.n3`, `std/list.n3` aggregates only | parity `std_list_map_filter` | No arrays/tensors, no statistics beyond sum/average/min/max, no plotting, no dataframe. Insertion sort O(n²) in `std/sort.n3` |
| Mobile (iOS/Android) | **not covered** | none | — | No mobile target, no app packaging. General C11 could in principle be cross-compiled by hand; that is untested and unsupported |
| Embedded / realtime | **not covered** | none | — | Needs a hosted C11 libc; 64 MiB heap budget, GC pauses, no interrupt/ISR model, no bare-metal target |
| WebAssembly | **blocked** (execution unproven) | `tools/nod3.py wasm`, `tools/wasm_target.py`, `tests/wasm_parity.py` | SKIP with probe evidence (below) | No emcc and no wasi-libc sysroot in the dev environment: linking fails (`crt1.o`, `-lc`, builtins). Harness + declared WASI surface exist; parity is **not** claimed until it runs green. WASI has no sockets/processes by design |
| Numeric computing | partial | `num` (IEEE-754 double), `int` (whole double ≤2^53−1), `sqrt/abs/floor/ceil`, `std/math.n3`, `std/format.n3` | parity `division_mod`, `std_format`; `bench/benchmark.py` | No bigint, no decimal, no complex, no trig/log/exp builtins; division by zero is a runtime error (not inf/nan) |
| Data structures / OOP | partial | lists, maps, nominal records, closures/`fn` values | parity `collections_record`, closure cases, `growth_containers` | No classes/inheritance/interfaces/generics; no sets/tuples (use map/list); equality on collections is identity; recursion depth ≤256 |
| Error handling | partial | result maps `{"ok","value","error"}` for fallible ops; runtime errors exit 2 with stack | parity `try_parse`, `assert_failure`, network/system error cases | No exceptions/try-catch in the language; expected failures are values, programming errors abort. No error type hierarchy |
| Testing / dev tools | partial | `nod3c --check` (fast diagnostics), parity corpus, fuzzers, consistency gate | `tests/fuzz_parser.py`, `tests/fuzz_extended.py`, `tests/check_consistency.py` | No unit-test framework for user programs, no debugger, no profiler, no formatter/linter, no LSP/editor support beyond the GBNF grammar (`grammar/nod3_general.gbnf`) |
| LLM code generation | partial | `LLM_SPEC.md` (~23 KB at M12) + module mini-specs, `--check` repair loop | `bench/llm/` (see its README for numbers and independence caveat) | Spec is a fixed context cost Python does not pay; measurement so far is **not independent** (author had project context); fresh-context protocol declared, external run still owed |
| Cross-platform native binary | partial | PE64 IR79 (Windows, no C compiler needed), General C11 elsewhere | parity corpus; CI matrix (Linux GCC/Clang, macOS, Windows MSVC) | Native ceilings are much lower than General (32 functions, 4 params, 32 KiB file read — `TARGETS.md` table); IR80 Unicode filenames experimental, not promoted; clean-Windows acceptance not yet done |
| Graph / seek DSL | partial | `graph "..." as g;` bridge, `g_seek` | parity `example_graph_bridge` | Legacy graph modules (≤12 General / ≤4 native); seek is sampled, last digits may differ between backends (declared divergence 4) |

## Reading the matrix

- The covered core is deliberately the scripting/data zone: text,
  JSON/CSV, dates, regex, filesystem, CLI, plus client TCP/HTTP, an
  embedded tabular store, offline packages, and capability sandboxing.
  That is the zone the M8–M11 milestones built, each module entering
  only with a parity case.
- The not-covered rows are scope decisions, not oversights to discover
  later: GUI, web server, ML/data science, mobile, embedded/realtime,
  concurrency, and TLS/crypto have no surface at all. A program that
  needs them needs another language or a future milestone with its own
  parity evidence.
- Blocked rows (SQLite, WASM execution) have interfaces/harnesses and
  named evidence for why they stop; they become covered only by
  removing the blocker and running the named test green — never by
  relabeling.
- Partial rows name the exact limit that bites; `TARGETS.md` is the
  normative list of ceilings and declared divergences when this matrix
  and a limit disagree.
