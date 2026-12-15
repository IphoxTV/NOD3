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
(90 checks at M13 blocco 3; 100 checks verified 2026-12-13, `make test` PASS from a clean copy).

Update 2026-12-13 (current state): head `e51ef03`, CI run #48 green
(Linux GCC/Clang, Windows MSVC + PE64 parity; macOS non-blocking),
parity corpus 78 cases, general regression 100 checks, 99 public
builtins, spec `LLM_SPEC.md` 14,262 bytes + `LLM_SPEC_CORE.md`
4,312 bytes (dated 90/90, 69-case and smaller-spec lines below are
the evidence at their date; reproducible current numbers with
attribution/boundary in `bench/numeri/README.md`). Rows below keep
their dated evidence; where a row says "local Linux only" or
"Windows evidence owed", that is the state at its measurement date.
Boundary of the green run: CI #48 executed the uploaded workflow
(matrix build + general regression + blocco A/B + Windows parity),
not every pack/integration suite named in the rows. The local
`.github/workflows/ci.yml` now also defines a `linux-extended` job
for those suites, but it is **not uploaded** (the GitHub integration
has no `workflows` permission; upload needs il maintainer via browser), so
extended-suite evidence remains local Linux only until that upload
and a green run. M14 pack evidence likewise remains local Linux
only unless a row says otherwise. Fronte C (2026-12-13) supersedes the rows below
where they say native non-ASCII paths are rejected or that
SQLite/ML are General-only: IR79 `try_*` file paths are WinAPI-W
UTF-8 and `try_sqlite_*`/`try_arr_*` run on both backends;
Blocco C (2026-12-13) adds `try_thread_*` on PE64 IR79 too
(thread blob; 78-case parity manifest, all `identical`; PE64
arm Unicorn-emulator-verified only — cooperative guest-thread
scheduler for thread cases — real Windows unverified —
`TARGETS.md` divergences 1 and 9).

## Matrix

| Zone (Python analogue) | Status | NOD3 surface | Evidence | Limits / what is missing |
|---|---|---|---|---|
| Scripting / automation glue | covered | whole language, `tools/nod3.py run/check`, REPL `tools/nod3repl.py` (maturita2 E: incremental compile, persistent state, rollback) | regression 90/90, parity 69 cases, `examples/std_demo.n3`, `bench/maturita2/test_e.py` | No `eval`, no dynamic import; REPL C compile per chunk (blocco C fast path: 5 chunk ~1.0-1.4 s) |
| Text processing | covered | builtins `split/join/lower/contains/slice`, `std/text.n3` | parity `strings_split_join`, `string_order`; regression | Byte strings: `len`/`slice` are bytes, `lower` ASCII-only, no Unicode case folding/normalization |
| JSON | covered | `std/json.n3` `parse_json` native both backends (cinque-b internal primitive, same API/semantics, zero new public builtin) + `to_json` | parity `std_json`; `bench/cinque_b/test_cinque_b.py` differential vs former std parser + Python, PE64 emulator parity, hostile fuzz; `bench/maturita2/test_cross.py` | Depth ≤64; numbers `%.15g` on write; unrepresentable bytes = `unsupported_byte`; parse 1.49 MB ~11.9 ms vs Python ~10.7 ms interleaved (1.11x, was ~279 ms interpreted; bench/cinque_b/REPORT.md); PE evidence emulator-only, real Windows unverified |
| CSV | covered | `std/csv.n3` `parse_csv`/`to_csv` | parity `std_csv`; fuzz input | RFC 4180 subset; no dialect sniffing, no typed cells (all `str`), ragged rows unchecked |
| Dates / time | partial | `std/datetime.n3`, `now_epoch`, `monotonic`, `sleep_ms` | parity `std_datetime`, `system_env_time` | UTC civil math only: no timezones/DST database, no fractional seconds in ISO parse, years 0000–9999, no leap seconds |
| Regex | partial | `std/regex.n3` | parity `std_regex`; fuzz input | Declared subset: no lazy quantifiers, backreferences, lookahead; byte semantics; step budget → `regex_limit` |
| Hashing / encoding | partial | `std/hash.n3` (SHA-256, SHA-1, FNV-1a native both backends, hash-native internal primitive, zero new public builtin), `std/kit.n3` `sha256_bytes`/`hmac_sha256` native, `std/encoding.n3` (base64, hex) | parity `std_hash`, `std_encoding`; `bench/hash_native/test_hash_native.py` differential vs former std + Python hashlib/hmac, PE64 emulator parity, raw-byte ASan fuzz | Scalar SHA ~7-10x above hashlib (no SHA-NI/NEON); input must fit a string (≤4 MiB) or byte list (≤1M), no streaming API; no MD5/PBKDF2, no zlib/gzip; PE evidence emulator-only, real Windows unverified |
| Filesystem | covered | `try_read_text`/`try_write_text_atomic`/`try_list_dir`/`try_mkdir`/`try_remove_*`/`try_rename`/`try_stat`, `try_read_bytes`/`try_write_bytes` (M13), `std/path.n3`, `std/fs.n3` glob | parity `file_roundtrip`, `system_fs`, `std_path`, `std_fs_glob`, `binary_bytes` | Binary I/O as list of num 0..255, cap 1,000,000 bytes (list entry cap); text read cap 4 MiB on both backends (M13); no recursive walk helper, no permissions/chmod, no symlinks API; IR79 `try_*` paths are WinAPI-W UTF-8 since Fronte C (emulator-verified, real Windows unverified) |
| Process / environment | partial | `try_run` (argv, no shell, timeout, captured stdout), `env`/`try_set_env`, `try_cwd`, `getpid`, `exit` | parity `system_run`, `system_env_time`, `system_exit`, `env_lookup` | stdout capture ≤32 KiB, stdin null, stderr inherited (not captured); no pipes, no signals, no background jobs, no shell |
| CLI tools | covered | `args()`, `std/cli.n3` `cli_parse`/`cli_help`, `read_stdin` | parity `llm_cli_args`, `std_cli`, `stdin_echo` | No subcommand framework, no completion generation; option forms are `--name value`, `--name=value`, `--flag`, `--` |
| Networking TCP | partial | `try_tcp_connect/send/recv/close` + `try_tcp_listen/accept` server (M13) | parity `network_errors`, `network_tcp`, `network_server`, `network_server_errors`; `tests/network_integration.py` | No UDP, no IPv6 literals, payload ≤32 KiB/call, ≤16 handles (client+listener), backlog 16, no SO_REUSEADDR, DNS bounded by OS resolver |
| HTTP client | partial | `std/http.n3` `http_get`/`http_post`, `std/https.n3` (M14) | parity `std_http`; hostile-response integration tests; `tests/m14_packs_integration.py` | http:// in http.n3, https:// in https.n3 (TLS row); body ≤256 KiB, POST body ~32 KiB, redirects ≤5, no cookies/auth helpers, no streaming |
| TLS / HTTPS / crypto | partial | `std/https.n3` over system OpenSSL loaded at runtime (M14 pack, `docs/https.md`) | `tests/m14_packs_integration.py`: local TLS server, self-signed rejected without CA, success with declared CA, hostname mismatch, downgrade refusal | General only (PE64 rejects at compile time); absent libssl = `https_unavailable`; verification always on, no client certs, no HTTP/2; still no AES/RSA/signatures/secure-random surface. No home-grown TLS, nothing vendored/linked |
| Database (embedded) | partial | `std/db.n3` tabular engine (own `NOD3DB1` format) | parity `std_db`; corruption/injection integration tests | Not SQL, not SQLite-format; ≤64 tables, ≤24 columns, ≤100k rows/table, scalar cells, single process, no indexes/joins; file ≤4 MiB both backends (M13) |
| SQLite | partial | `std/sqlite.n3` over system libsqlite3 loaded at runtime (M14 pack, `docs/sqlite.md`) | parity `std_sqlite_pack` (declared divergence); `tests/m14_packs_integration.py`: injection, rollback, BLOB, real SQLite file | Both backends since Fronte C (`try_sqlite_*` on PE64 IR79 too, emulator-verified; real Windows/`winsqlite3.dll` unverified); absent library = `sqlite_unavailable`; amalgamation deliberately not vendored (~10.5 MB, ~38 s compile); ≤10000 rows/64 cols per query, params always bound; ATTACH/VACUUM INTO/load_extension denied (blocco C) |
| Packages / dependencies | partial | `tools/nod3pkg.py`, `import "pkg:name"`, semver+backtracking resolver, lockfile + SHA-256, signed registry (HMAC/Ed25519, graph hash, yank/deprecate, mirror bundle, verified cache), **self-hosted read-only HTTP registry** (`registry serve`, bearer token, signature verified before archive download), bundled libs `libs/` (textkit/statkit/datekit/tablekit) | parity `package_import`; `tests/package_integration.py`; `tests/registry_http_integration.py` 42/42 (build+serve+search/install/run, selective closure download, project config `registry use`, fingerprint, tampered archive/index over HTTP refused, publish-while-serving) | No public/central registry, no accounts, publish stays local (HTTP is read-only transport, never a trust root); plain HTTP = trusted LAN only (TLS via reverse proxy); one version per name per project, no prerelease semver, no revocation list (key custody is the root); install downloads/verifies exactly the chosen closure from the signed index (blocco D; `registry verify` remains the full-archive audit) |
| Sandbox / capabilities | partial | `capabilities` declaration incl. `native` (M14), compile-time enforcement, lexical file roots, typed `native fn` declarations (`docs/native.md`) | regression hostile-sandbox checks; parity system/network cases; `tests/m14_packs_integration.py` compile-error cases | Opt-in: **no declaration = legacy full access** (except native declarations, which always require `capabilities native`); roots are lexical (symlinks not resolved outside agent mode); enforcement by reachability from main (dead imports do not force declaration, maturita2 D); `"./data"` roots anchor to source dir on General, fail closed on PE64 (declared divergence); native code trusted once declared; agent mode adds default-deny + budgets + audit/replay on General and PE64 IR79 (emulator-verified, stderr trace positions General-only, real Windows unverified); not an OS sandbox |
| Concurrency / async | partial | `std/event.n3` event loop + `std/task.n3` cooperative tasks (both backends) + real OS threads `std/thread.n3` copy-semantics, channels, cooperative cancel, both backends (PE64 thread blob Blocco C, `docs/thread.md`) | task: `tests/m14_blocco_b_integration.py`; thread: `tests/sistema_thread_integration.py` (TSan/ASan), parity `thread_pack`/`thread_channel`/`thread_copy_cancel`/`thread_worker_error`/`thread_pack_coexistence` identical, PE64 emulator cooperative scheduler; `tests/thread_pack_coexistence_integration.py` (thread+sqlite+headless graphics+array+https main-thread, worker refused, TSan) | No shared mutable heap, GC paused while workers alive, no async/await syntax, no preemption in tasks; https/sqlite/graphics/array packs main-thread-confined with threads (worker = `thread_unsafe_builtin`), user `native fn` + threads refused at compile time; PE64 thread evidence emulator-only, real Windows unverified |
| GUI / desktop apps | partial | `std/graphics.n3` own C11 software framebuffer pack under `capabilities graphics`: batched draw commands, 3x5 text, frame hash, own PNG/PPM, real native window on all three desktops (Win32, Cocoa via dlopened AppKit/objc_msgSend, X11 via runtime libX11) with declared headless fallback, widgets as data (`std/ui.n3`), complex desktop as data (`std/desktop.n3`: menubar/toolbar/tree/table/split/dialog/statusbar/textarea/groupbox, light/dark/high_contrast themes, a11y tree/validate, DPI geometry scaling, intra-app drag&drop, system clipboard in window mode (headless declares `clipboard_unavailable`), nested layout containers, proportional anti-aliased text, `docs/desktop.md`), software 3D with homogeneous 6-plane clipping + textures (`std/gfx3d.n3`), OpenGL and system audio through typed native declarations (GLX/WGL/NSOpenGL, ALSA/WinMM/NSSound examples) (`docs/graphics.md`) | `tests/blocco_a_integration.py` (CI on Linux/macOS/Windows: gfx3d unit 24 assertions, branch compiles, window + GL pixel + audio probes per platform; locally GLX exact pixels on Mesa llvmpipe, X11 under Xvfb, ALSA null); `tests/sistema_gui_integration.py`; `tests/desktop_scenarios.py` 87 PASS independent scenarios (menu/dialog/focus/clipboard/dragdrop/a11y/dpi/invalid theme; blocco C docs+test independent of the module author); `bench/blocco_a/REPORT.md`; blocco B: `tests/blocco_b_unit.n3` 19 assertions (all-plane clipping, duplicate clip vertices, forged textures, tiny near) + `tests/blocco_b_stub_integration.py` 13 checks executing the WinMM/NSSound/WGL/NSOpenGL examples against recording stub libraries on Linux (marshaling/sequence/defined-failure proof, not OS runtime proof), `bench/blocco_b/REPORT.md` | General only (PE64 rejects `try_gfx_*`); no GPU pack (OpenGL is FFI-declared, immediate-mode, renderer string is the evidence, shader `char**` unreachable), no image loading/mipmaps/per-vertex shading, fixed bitmap font, PNG stored (uncompressed); desktop widgets are software pixels (no native controls, no OS screen-reader/drag/IME/printing, no text-selection model, dialog non-modal, DPI scaling geometry-only; Win32/Cocoa window paths not executed on real machines for the desktop improvement (Xvfb/X11 locally)); Cocoa/WGL/WinMM/NSSound runtime proof is the CI run on those platforms (macOS job non-blocking), not a local run |
| Web backend / server | partial | `std/web.n3`: routing with `:params`, methods/405, query/form/JSON bodies with limits, signed session cookies (own SHA-256), escaping templates, static files under capability roots, cooperative multi-client server + background tasks, HTTP keep-alive/pipelining, chunked streaming responses, RFC 6455 WebSocket (fragmentation, ping/pong, close, 262144 cap, strict validation with defined closes 1002/1003/1009), absolute anti-slow-loris deadlines (`docs/web.md`) | `tests/m14_blocco_b_integration.py` 35/35; `tests/superare2_web_integration.py` 47/47 (keep-alive, pipelining, HEAD, streaming, hostile WS/HTTP, deadlines); `bench/superare/web_bench.py` HTTP 8.127 vs Node 6.245 req/s, WS ~pari a Node (dettagli/caveat `bench/superare/REPORT.md`) | No TLS server (HTTPS pack client-only, use a reverse proxy), no chunked requests/multipart/permessage-deflate, invalid UTF-8 text frames not 1007-validated, static text only (binary 415), slow handler blocks, serving General-only via `try_poll`, ~13 s C compile for the import chain |
| ML / data science | partial | `std/ml.n3` dense f64 array pack (`include/nod3_pack_array.h`, own C11, no BLAS/numpy, no capability): elementwise/matmul/dot/zscore/softmax, stats, linreg, k-means, 2-layer MLP train+predict (M14 Blocco C, `docs/ml.md`) | parity `std_ml_pack` (declared divergence); `tests/m14_blocco_c_integration.py`; `bench/m14_blocco_c_bench.py` matmul 256 ~10-12 ms vs Python pure ~810 ms, ~numpy 1.26.4 here; dot 1M ~1.1 ms vs ~60 ms; MLP train 240 pts ~318 ms vs ~1062 ms, tiny XOR training 3.5x slower than Python (declared) | Both backends since Fronte C (`try_arr_*` on PE64 IR79, emulator-verified, real Windows unverified); f64 2-D only, no sparse/autograd/GPU/threads/plotting/dataframe; 64 live arrays, 4M elems each, 8M live total; Windows/macOS not yet evidenced |
| Mobile (iOS/Android) | partial (Android app packaging + platform API proven, store-preparable, iOS not covered) | `examples/mobile/sensor_app.n3` v1.2.0 one NOD3 program: `tools/nod3_mobile.py build-all` (NDK/SDK/JDK/bundletool outside repo) -> debug APK+AAB debug-signed/debuggable + release APK+AAB unsigned/not debuggable, each arm64-v8a+armeabi-v7a+x86_64 NativeActivity (no dex), icon/strings resources, bundled asset, minSdk24/targetSdk35, 16 KB ELF LOAD alignment; native glue: touch/key/long-press input, full lifecycle + save-instance-state, internal-sandbox storage + external-storage export, user-gesture TCP/HTTP-HEAD network probe, OpenSL ES tone audio (AAudio dlopen-probed, never linked), accelerometer, AConfiguration/AAssetManager, text labels over bucket bars; `store-check` + listing/privacy drafts + rendered screenshot (`docs/android-store.md`); static Android ARM64 exe + qemu from before | `tests/android_blocco_e_integration.py` 25 PASS, 0 SKIP + `tests/android_blocco_d_integration.py` 30 PASS, 0 SKIP (toolchain declared): debug APK 398,008 B apksigner v2/v3, debug AAB 392,260 B bundletool validate, release unsigned APK 162,085 B (apksigner refuses) + AAB 162,232 B validate, badging code3/min24/target35/2 permissions/optional features/3 ABIs, DT_NEEDED+symbol checks (no AAudio link), store-check 14 PASS, hosted+qemu storage/net identical, host-tested tone/gesture/sensor/export logic; `docs/mobile.md` Blocco E | On-device/emulator run unverified (no /dev/kvm or emulator image here; x86_64 .so packaged not executed; targetSdk35/OpenSL/sensor/export compile+host-logic only; unlock: adb install + checklist in docs/mobile.md), no iOS/Xcode, release artifacts unsigned by design (no store upload/publication signing; owner steps in docs/android-store.md), no notifications/camera, net probe plain TCP/HTTP not HTTPS |
| Embedded / realtime | partial (freestanding + arena profiles) | Declared subset enforced by `tools/nod3_embedded.py` (incl. imports); hosted arena profile (blocco 8) and freestanding runtime `include/nod3_freestanding_runtime.h` (SUPERARE2 blocco 5): no hosted headers/malloc/GC, static arena, board hooks, exact %.15g, transcendental math rejected by name | `tests/superare2_mobile_embedded_integration.py` 24 PASS; `bench/superare/blocco5_bench.py`: sensor 1M steps freestanding exe 25,888 B stripped vs 71,928 arena hosted, deterministic output identical across profiles, gc 0, ARM64 qemu identical, aarch64-unknown-none object undefined = 4 board hooks only; `docs/embedded.md` | No specific MCU board port (startup/linker/UART/ISR/MMIO), no hard-realtime claim on hosted OS, f64 only (no fixed-point/FPU-less), pow integer-exponent only, arena exhaustion fatal-by-design |
| WebAssembly | partial (proven locally, not in CI) | `tools/nod3.py wasm`, `tools/wasm_target.py`, `tests/wasm_parity.py`, local playground with own WASI shim (`tools/playground/`, headless Node proof) | wasi-sdk outside repo: corpus 60 PASS / 0 FAIL / 9 SKIPPED of 69 under Node WASI; playground demos fib/loop/wordcount output identical to native via repo shim (`tests/superare_tooling_integration.py`) | Toolchain not vendored, no WASM CI job; playground precompiled only; WASI has no sockets/processes/dlopen by design |
| Numeric computing | partial | `num` (IEEE-754 double), `int` (whole double ≤2^53−1), `sqrt/abs/floor/ceil` + `sin/cos/tan/asin/acos/atan/atan2/sinh/cosh/tanh/log/log10/exp/pow` (M13 blocco 3, both backends), `std/math.n3`, `std/format.n3`, merge sort `std/sort.n3` | parity `math_builtins` (12-digit rounding), `math_domain_log/pow`, `math_overflow_exp`, `std_sort`; `bench/benchmark.py` | No bigint, no decimal, no complex; trig \|x\|≤1e7 declared bound; domain/overflow/division-by-zero are runtime errors (never inf/nan); last-ulp may differ libm vs x87 |
| Data structures / OOP | partial | lists, maps, nominal records, closures/`fn` values | parity `collections_record`, closure cases, `growth_containers` | No classes/inheritance/interfaces/generics; no sets/tuples (use map/list); equality on collections is identity; recursion depth ≤256 |
| Error handling | partial | result maps for fallible ops (+ idiom ok_then/err_prefix chaining); runtime errors exit 2 with `at fn() (file:line)` trace (maturita2 A); near-miss map-key reads are compile errors | parity `try_parse`, `assert_failure`; `bench/maturita2/test_a.py` 25/25 error positions, `bench/maturita2/test_d.py` typo cases | No exceptions/try-catch; expected failures are values, programming errors abort. PE64 agent trace names only |
| Testing / dev tools | partial | `std/test.n3` framework, `nod3c --check` with repairs, formatter/docgen in Python and self-hosted in NOD3 (`tools/nod3fmt.n3`, byte-parity on 282-file corpus), minimal LSP (`tools/nod3_lsp.py`: diagnostics+repair quickfix, formatting, symbols), task step debugger + replay (`std/task_debug.n3`), lint/REPL/record-replay debugger (`tools/nod3lint.py`, `tools/nod3repl.py`, `tools/nod3dbg.py`, maturita2 E), local WASM playground | `tests/superare_tooling_integration.py` 35/35, `bench/maturita2/test_e.py`, parity `std_test_framework`, fuzzers, consistency gate | LSP no hover/completion/rename; debugger is batch record/replay (break-only instrumentation blocco C; --trace still prints per statement), not live breakpoints; no profiler; assertions cannot catch runtime errors |
| LLM code generation | partial | `LLM_SPEC.md` (14.4 KB after diet+agent lines, was 33.7 KB), `intent agent` default-deny/budgets/audit/replay (docs/agent.md, bench/agent/) + module mini-specs, `--check` repair loop | `bench/llm/` (see its README for numbers and independence caveat) | Spec is a fixed context cost Python does not pay; measurement so far is **not independent** (author had project context); fresh-context protocol declared, external run still owed |
| Cross-platform native binary | partial | PE64 IR79 (Windows, no C compiler needed), General C11 elsewhere | parity corpus; CI matrix (Linux GCC/Clang, macOS, Windows MSVC) | Native ceilings: 1024 functions with tree-shaking (maturita2 B, was 256), 24 params, 64 locals, 2048 literal slots, 12 graph modules, 4 MiB file read (`TARGETS.md`); anchored capability roots fail closed on PE64; IR80 experimental; clean-Windows acceptance not yet done (emulator evidence only) |
| Graph / seek DSL | partial | `graph "..." as g;` bridge, `g_seek` | parity `example_graph_bridge` | Legacy graph modules (≤12 modules both backends since M13; ≤16 nodes, ≤4 inputs/seek axes native); seek is sampled, last digits may differ between backends (declared divergence 4) |

## Reading the matrix

- The covered core is deliberately the scripting/data zone: text,
  JSON/CSV, dates, regex, filesystem, CLI, plus client TCP/HTTP, an
  embedded tabular store, offline packages, and capability sandboxing.
  That is the zone the M8–M11 milestones built, each module entering
  only with a parity case.
- Mobile and embedded/realtime later moved from not-covered to
  **partial** (see their rows: Android APK proven, on-device run
  unverified, no iOS; freestanding/arena embedded profiles, no
  specific board port). This bullet previously said they had "no
  supported surface", which the rows had already superseded;
  corrected 2026-12-13. `docs/mobile.md` / `docs/embedded.md`
  record the exact evidence and what would unlock more.
- M14 Blocco C moved ML/data science from not-covered to partial
  with a dense array pack we own (no BLAS/numpy dependency, no
  capability: pure computation) and measured advantage vs pure
  Python (matmul/dot ~50-70x, demo-size MLP training ~3.3x; tiny
  training loses on call overhead, declared in `docs/ml.md`).
  Partial, not covered, until Windows/macOS evidence exists.
- M14 Blocco B moved GUI/games, concurrency/tasks, and web backend
  from not-covered/partial-primitive to partial with running local
  evidence (`tests/m14_blocco_b_integration.py`,
  `bench/m14_blocco_b_bench.py` vs Python): own software framebuffer
  (no SDL), cooperative tasks (real threads added later, sistema/Blocco C rows above), and a pure-NOD3 web
  backend (no framework install). Partial, not covered, until
  Windows/macOS evidence exists; the declared limits in each row
  (widgets-as-data added later; still no task preemption, no TLS server) are the price of not
  changing the language's nature.
- M14 Blocco A moved TLS/HTTPS, SQLite, and concurrency/event-loop
  from not-covered/blocked to partial by actually running them green
  locally (`tests/m14_packs_integration.py`), as capability packs:
  isolated runtime headers included only when used, system libraries
  loaded at runtime by declared base name, nothing vendored, nothing
  linked at build time, defined unavailable errors, General-only
  with PE64 compile-time rejection as declared divergence. They are
  partial, not covered, until Windows/macOS evidence exists. WASM is
  partial until its toolchain is in CI.
- Partial rows name the exact limit that bites; `TARGETS.md` is the
  normative list of ceilings and declared divergences when this matrix
  and a limit disagree.

Idee batch 2026-12-12: schema-as-data con repairs, exact decimals, UI dichiarativa, zone rules, kit (url/hmac/uuid/ini/template/stats/set/queue), formatter/docgen tool. Domande/risposte in docs/DESIGN_QUESTIONS.md; test tests/idee_integration.py.

## Tesi comparative (2026-12-12)

`docs/TESI.md`: famiglie Python/JS/Go/Rust/Java-C#/C-C++/Lua/PHP-Ruby/Swift-Kotlin/SQL/Shell/WASM/Excel, tesi NOD3-native e prove locali `bench/tesi/run_tesi.py` (`bench/tesi/results.json`). Spec invariata 14.026 byte, nessun builtin nuovo. Sconfitte dichiarate: ecosistemi, mobile, prestazioni C grezze, tooling, parallelismo multicore.

SUPERARE chiusura 2026-12-12 (blocchi 1-10, locale, no push): verdetti
e tabella finale in `bench/superare/REPORT.md` e `docs/TESI.md`.
Self-hosting parziale (formatter NOD3, parita' corpus 282 file),
tooling minimo (playground WASM locale, LSP con repair quickfix,
debugger task con replay) in `docs/tooling.md`; gate finali:
regressione 90/90, parita' General 69/69 (native SKIPPED),
consistency PASS builtin 92, fuzz 0 crash, large/agent/package/
web/idee/blocco68/tooling PASS. Spec 14.519 byte.

SUPERARE2 blocco 1 prestazioni (2026-12-12, locale, no push):
int64 locali provati (range analysis lo/hi, fallback double sopra
2^53-1 con semantica identica), idiom-loop con guard, depth frame
come parametro nativo, check fused in contesto int. Loop10M
7,16 ms (C 6,75; prima 14,37; checked senza idiom 8,38), fib25
1,77 ms mediana startup incluso (C 1,43; target 1,2 non raggiunto
su VM condivisa), LCG 52,1 (C 50,4), array 46,5, sort 12,1.
Gate: regressione 90/90, parita' General 69/69 (native SKIPPED),
consistency PASS, fuzz 0 crash, large PASS, agent 12/12, confini
int64 41/41 differenziale pre/post. Spec 14.519 byte invariata,
builtin 92. Dettagli `bench/superare/REPORT.md`.

SUPERARE2 blocco 2 token LLM (2026-12-12, locale, no push):
zucchero condiviso (list/map literal, for-in, compound assign,
import corto, script mode), std/idiom.n3 schema/report/data,
spec core 4.965 B + full 13.356 B, builtin 92. Bench 20 task
nuovi non indipendente byte/4: primo colpo 20/20 vs Python 19/20,
output 3.380 vs 3.797 B (0,89x), totale 3.034 vs 2.040 tok stimati:
totale <= Python non raggiunto su 20 task, break-even spec
non-cached 238 task (causa e leve in bench/superare/REPORT.md).
Gate regressione 90/90, parita' 69/69 native SKIPPED, consistency
PASS, fuzz 0 crash, integration token 19/19, nucleo invariato.

SUPERARE2 blocco 6 dati/GUI + sintesi finale (2026-12-12,
locale, no push): dizionario stringhe->codici densi hash C
(3,49 ms/200k vs 6,89 factorize pandas), groupby_agg
count/sum/avg/min/max un passaggio (0,85 ms vs 29,91 pandas,
152,56 sqlite3; 200k righe/100 categorie stringa, oracolo),
join_lookup hash sparse (2,94 vs 26,12/125,77), UI
disabled/hover/wrap/Home-End, audio stats/gain/concat PCM
verificato (WAV oracolo), libasound sondata via FFI
tipizzata 1.2.11, playback nativo non fatto (API a puntatori
fuori firme scalari, dichiarato), breakout 2.741 vs 611 fps
Python, dashboard esempio 54,7 ms exe 192.320 B. Bug
preesistente floor/ceil su coppia i64 non-exact corretto.
Gate: regressione 90/90, parita' 69/69 native SKIPPED,
consistency PASS builtin 92, fuzz 0 crash, integration
blocco6 43/43, blocco68 21/21, m14 packs 13/13, m14 C 31/31,
spec 13.356/4.965 B invariate. Sintesi finale 6 blocchi con
superato/non-superato e decisioni residue (GitHub, Windows,
device) in bench/superare/REPORT.md.

Cinque leve 2026-12-12 (locale, no push): pack array parallelo
deterministico SIMD/thread Linux (riduzioni ordine fisso
dichiarato, ulp vs naive; Windows/macOS/WASI sequenziali stessi
blocchi), layout memoria fusi (memoria live -35/-52%, pausa GC
mediana ~0,30x e somma pause ~0,27-0,30x rimisurate con
protocollo riproducibile bench/leve/gc_pause_bench.py, picchi
40-65ms residui in entrambe le varianti; collezioni vuote piu'
care), std/canon N3C1,
tools/nod3proof prova sottoinsieme, std/uncertain. Spec
13.356 B, builtin 92. Dettagli docs/leve-*.md.

## Audit2 (2026-12-13): install closed, residual weaknesses ordered

Documentary synthesis of the four audit2 fronts; every number below
is from its front report, with attribution and boundary. Full
synthesis: `docs/TESI.md` (final section) and
`bench/audit2_sintesi/README.md`. No push, license/visibility
untouched.

**Installation — closed on Linux** (`bench/audit2_install/REPORT.md`).
`cmake --install` / `make install PREFIX=<dir>` now produce a
self-contained, relocatable prefix mirroring the checkout root
(`bin/nod3c` + `bin/nod3` launcher, `std/`, `include/`, `tools/`,
examples/demo/docs; `DESTDIR` supported, CMake and Make trees
identical, launcher byte-identical). Verified 2026-12-13 by
`tests/install_layout.py` (clean copy, scrubbed environment, no
`NOD3_HOME`, different cwd, prefix renamed and re-run): all checks
PASS, 114.1 s total including two full compiler builds; standalone
exe links only `libc` + `libm`. Measured that day on a shared VM
under load (wall includes that load): full prefix 174 files,
1.99 MB content (`du` 2.4 MB); minimal prefix
(`NOD3_INSTALL_EXTRAS=OFF`) 95 files, 1.70 MB; `bin/nod3c` 385,400
bytes (GCC 13.3 `-O2`/Release). Boundary versus prebuilt-binary
distributions (Python/Node/Go): no binary release and no package
manager yet; a C11 compiler is required once to build `nod3c` and
again to compile each program, plus Python 3 for the `nod3` runner
(not for `nod3c` or produced executables). Still owed: Windows
`build.bat install` / CMake-on-MSVC not executed on Windows;
true read-only prefix not proven as root (per-user cache path proven
via `NOD3_CACHE_HOME`); tools other than nod3.py/fmt/pkg/lint not
verified one by one in installed mode; CTest registers
`install_layout` but current CI does not run ctest.

**Residual weaknesses, ordered by impact — as diagnosed at audit2,
before leve 1–5** (current state in "Leve 1–5" below; the 1.28 µs
and 173 MB figures are historical, not current):

1. **Closure call cost ≈ 1.28 µs/call** (`bench/audit2_perf/REPORT.md`):
   tree walk with a closure visit +336 ms over the plain recursive
   walk for 262,143 calls; sort with a constant comparator +230 ms
   over construction for ~780k comparisons. Generated C allocates an
   argument list per fn-value call, then dispatch does enter + roots
   registration + typed checks + switch. Taxes sort_with,
   map/filter_list, group_by, tree walks, task/event APIs. Proposed:
   fn pointer+env in the value, arity-specialised call sites,
   inlined dispatch, skip enter/roots for leaf closures; mirror on
   PE64 IR79. Context, same front: 11 fresh idiomatic workloads
   (not same-algorithm; asymmetries declared), median wall with
   startup included, 7 interleaved reps, shared VM load 0.8–4.9
   across sessions; Go/Rust/Lua/Java not installed, no numbers for
   them. After std fixes, words_count/map_mixed/rows_filter_sort are
   ~0.92×/1.02×/0.97× Python total (interleaved ratios, load
   2.07 → 4.92 session); upper 2.8×, json_write 3.0×, csv 1.7×,
   sort_closure 4.3×, tree 0.62× Python / 1.6× Node remain.
2. **Interpreted std where neighbours have native code**: `to_json`
   (+150 ms over construction for 20k records, per-byte escape
   validation), `upper` (26 C passes vs one native pass; C total
   2.6–3.5 ms), `parse_int_or` in a CSV sum loop (+82 ms / 30k calls
   ≈ 2.7 µs each), `to_csv` (4 `contains` scans per cell). Proposed
   internal primitives in impact order: `__json_write`, `__upper`,
   `__parse_int_or` (precedent `__json_parse`/`__hash`); each needs
   the four-surface treatment, none is std-only.
3. **Compile time is gcc re-optimising the runtime header**: baseline
   session medians of 3, `--no-cache`, hello 803 ms, hello_std
   897 ms, rows (idiom) 3,411 ms; frontend 49 ms, gcc -O2 on the
   945 B generated hello.c 882 ms because it includes the 193,826 B
   runtime header; rows generated C 206,161 B (whole idiom graph, no
   import tree-shaking). Proposed: runtime built once as
   object/archive (or PCH) and linked, declarations-only header for
   generated code; and/or default -O1 with -O2 opt-in after wider
   validation. (py_compile 60 ms / node --check 90 ms in that session
   produce no native exe — declared non-equivalent.)
4. **Compiler peak memory ≈ 173 MB, token ≈ 1 KB**
   (`bench/audit2_sec/REPORT.md`): a valid 8000-statement program
   peaks at ~173 MB after the desugar guards (was ~353 MB / 2.32 s,
   now 0.31–0.38 s). Root: `GPToken` ~1 KB (`char s[1024]`) and ~3
   live copies per pass. Real fixes (smaller token or string
   interning) touch every backend. Same front: hostile nesting that
   segfaulted (~120 nested lambdas) or OOMed (800 parentheses ~775 MB
   peak, else-if/call-chain/not chains ×2000) is now a defined
   refusal in ≤0.1 s; 19/20 typical errors stopped by `--check` with
   `file:line:col`, 11 with mechanical `repair:{...}`.
5. **Native FFI is trusted: wrong declared signature segfaults**
   (`bench/audit2_sec/REPORT.md`, medium severity; boundary stated
   in `docs/native.md`): with `capabilities native`, declaring
   `system` from libc executes arbitrary native code by design, and
   a wrong signature such as `strlen -> str` segfaults instead of a
   defined error. Not fixable in the frontend without knowing the
   true signature. Lower residuals from the same front: plain
   capability roots and file imports follow symlinks out of the tree
   (lexical only, declared in code; anchored roots and agent mode
   deny); `for x in m` on a map variable and `s[0]` on a str variable
   remain defined runtime errors with a generic message; import typo
   gets no did-you-mean.

**Token / fresh run** (`bench/audit2_token/README.md`, method
`ceil(byte/4)` + word count, no provider usage): core
`LLM_SPEC_CORE.md` 4,607 → 4,345 B (−262, −5.7%, ~1,152 → ~1,087
estimated tokens), full spec 13,218 → 13,375 B (added names only);
the 56 idiom names required in core by the test_b4 gate are the
~700 B floor against deeper cuts. The new fresh-context run
(8 sealed tasks, run1) was executed and scored 2026-12-13: NOD3
8/8 first-shot, Python 8/8, zero repair; estimated tokens cold
12,233 vs 2,583 (4.7×), shared-prefix-once 3,917 vs 2,107 (1.86×);
same Muse Spark family, operator-attested, not an external model.

## Leve 1–5 (2026-12-13): applied, with attribution and boundary

Source: `bench/debolezze/REPORT.md` (same-session interleaved A/B,
byte-identical stdout; absolute numbers are session/load-bound).

1. **Closure call** — arity-specialised dispatch (≤8 args, no
   per-call argument list; shared desugar, General + PE64 IR79;
   >8 legacy): sort 0.502×, map 0.571×, filter 0.604×, tree
   0.641×, no-closure control 1.002×. Tree-minus-plain attribution:
   0.60 → 0.18 µs/call overhead in that session (audit2's 1.28 µs
   was a heavier-load session, not current); the argument list was
   ~70% of the overhead. Boundary: dispatch + lambda remain real
   calls (enter/roots/checks); inlining dispatch needs per-backend
   codegen, not done.
2. **Internal primitives** `__json_write`/`__upper`/`__parse_int_or`
   behind existing std wrappers, zero new public builtins (92-name
   surface unchanged), PE64 mirror: json_write 0.303× audit2 shape
   (0.127× pure), upper 0.091× (0.032× pure), csv_roundtrip 0.840×
   (`parse_csv`/`to_csv` still interpreted), parse_int 0.471× pure.
   Boundary: memory/agent accounting and resource-error crossing
   points shift (declared); undocumented std helpers removed;
   per-backend byte quirks replicated, not unified.
3. **Compile time** — default stays `-O2` (`-O1` measured, rejected
   as default: tight loop ~2× slower GCC; opt-in `--opt1`); cached
   runtime PCH keyed by SHA-256 over headers/pack defines/compiler/
   flags, plain-compile fallback on any failure, `NOD3_NO_PCH=1`.
   Runner: hello GCC 756→525 ms, hello_std 853→647, rows
   3,294→2,936; largest TUs save 5–10%, within noise. Boundary at
   the time: no PCH on Windows/MSVC, macOS not executed;
   large-program compile is dominated by optimising generated
   code — import tree-shaking remains open. Update 2026-12-14:
   MSVC PCH integrated in tools/nod3.py (/Yc stub + /Yu, keyed by
   headers/pack defines/opt/compiler/arch/SDK env, plain fallback,
   mock-cl gate locally; real cl proof on the Windows PC pending
   in the patch APPLY sequence). Ledger TU on that PC: 42.81 s
   MSVC /O2 plain, 37.349 s with a manually built PCH (creation
   0.549 s) — parsing is ~5.5 s, O2 codegen dominates the rest
   and no PCH skips it. Local profile (VM under load, CPU time,
   output byte-identical across all configs): GCC -O1 15.82 s /
   -O2 22.61 s CPU, Clang -O1 11.94 / -O2 15.29; PCH saves
   0-4.4% locally (header-only TU 0.23-0.58 s; opt+generate is
   93% of GCC -O2, dominated by generated ui+app functions with
   always_inline runtime helpers inlined in, ui_widget_cmds_pal
   alone 9.3% of .text). Clang thread-pack PCH was silently
   never engaging (creation lacked -pthread): fixed, gated.
   Split TU as-is is semantically broken (static runtime state
   duplicated per TU: thread/gfx/sqlite tables diverge, proven
   in simulation) and serially slower; it becomes valid only
   with a declarations-only header + one cached runtime object
   (extern state), the declared open lever together with
   emit-time pruning of unreachable functions. Update
   2026-12-14 (real Windows PC): integrated MSVC PCH gave no
   gain there (plain 39.623 s, PCH cold 39.843, warm 39.221;
   /O1 and /Ob1 within noise; try60 PASS 41.93 s) — the
   manual-PCH saving did not reproduce, codegen dominates.
   Emit pruning then landed in the General frontend:
   unreachable definitions/prototypes discarded after full
   body validation (--check stays strict), pack defines
   follow reachable code only; Ledger generated C
   772,198 -> 533,762 bytes (-31%), definitions 177 -> 114,
   output hash unchanged (try60/app_ledger gates). MSVC A/B
   of the pruned TU is the pending PC proof in APPLY.
4. **Compiler peak memory** — interned token text, `GPToken`
   1,048→32 B, calloc/released collect tables: stmt8000
   173.3→9.4 MiB RSS (0.054×), 252.7→35.4 ms; large801
   123.0→11.2 MiB; hello 13.3→3.3 MiB. ~173 MB is no longer
   current. Boundary: distinct strings retained for the whole
   compilation; calloc saving measured on Linux/glibc; Windows/
   MSVC not executed; `GPParser` keeps ~5.2 MB virtual fixed-cap
   tables (touched pages only).
5. **Trusted FFI narrowed** — 302 known libc/libm prototypes
   (libraries `c`/`m`/`msvcrt`/`ucrtbase` only): wrong declared
   signature is a compile error naming both signatures (before:
   `strlen->str`/`stdin()` segfault, negative `strcmp` read as
   4294967295, `sinf` garbage); calls adapted to the true signature
   (int32 sign-extension, float, opaque handle, int range check).
   No measured overhead (44.1→44.1 ms, 900k calls). Boundary:
   unknown libraries/symbols remain trusted as declared (wrong
   signature can still crash, as in C); no denylist (bypassable);
   `str` passes NOD3 string storage address; Windows/macOS not
   executed for this lever.

Remaining residuals: non-inlined closure dispatch, interpreted
`parse_csv`/`to_csv`, large std-graph compile time without
tree-shaking, trusted FFI for unknown symbols, lexical-only
symlinks, generic runtime errors for `for x in m` / `s[0]` on
variables, no import did-you-mean. PE64 evidence is the Unicorn
emulator where declared, never real Windows; native IR79 parity
on Linux is SKIPPED, not PASS.

## Sistema tutto (2026-12-13)
Widget/3D software/Win32 window pack, FFI handle/bytes/out+nod3ffi,
thread veri copy-semantics (builtin 99), registro firmato, install
relocabile+bundle, matmul FMA packed. Dettagli e confini:
`bench/sistema/REPORT.md`. Mobile store escluso per ordine del maintainer.
