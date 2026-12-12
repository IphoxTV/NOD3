# Embedded / realtime (M14 Blocco C): honest boundary, measured

Status: **freestanding arena runtime covered** (SUPERARE2 blocco 5,
bottom of this file) plus the hosted arena profile (blocco 8);
specific MCU board port / hard realtime still not covered. The original
measured boundary follows the update.

## Measurements (local Linux x86_64, GCC -O2, 2026-12-12)

Reproducible via `tests/m14_blocco_c_integration.py` (embedded
section) and `bench/m14_blocco_c_bench.py` (startup).

- Hello program: executable **21,544 bytes**, process startup
  **~1 ms** median (spawn included), max RSS **~8.5 MiB**
  (mostly glibc). The small exe is real: unused runtime is
  dead-stripped by the C compiler.
- Minimum heap: hello still runs with the managed-heap budget
  compiled down to `N3G_MAX_ALLOC=1024` (the budget is a
  `#define`, overridable at C-compile time; default 64 MiB).
  A program that only computes on numbers allocates almost
  nothing. But the budget is a *cap*, not a footprint: the
  allocator charges bookkeeping per allocation, and a modest
  program keeping 20,000 small lists reports
  `memory_used` ≈ **6.9 MB** and ~56 MiB RSS.
- GC pause: on that program, one explicit `gc()` freeing
  ~1.27 MB takes **~13 ms**; after churning 200,000 temporary
  lists, `gc()` freeing ~4.1 MB takes **~36 ms**. The collector
  is a tracing mark/sweep over the allocation list: pause grows
  with live+dead heap, is not incremental, not generational,
  and auto-GC triggers at statement boundaries when the
  threshold is crossed. That is fine for scripting and fatal
  for hard realtime deadlines.
- Hosted libc surface: the runtime header includes stdio/
  stdlib/string/math plus POSIX (sockets, dirent, poll, signal,
  wait) or Win32 branches. Even hello links malloc/free, stdio,
  exit, floor, qsort… There is no freestanding mode: no
  `main`-less entry, no static-arena allocator, no
  interrupt/ISR model, no volatile/MMIO surface, no
  fixed-point or no-FPU profile (numbers are f64 everywhere).

## Why a freestanding subset was not built here

A credible embedded profile is not a flag; it is a second
runtime contract: arena allocator with a declared ceiling,
no GC (or a bounded one), no hosted headers, a defined entry
point and I/O hooks, and a parity corpus proving the subset
means the same thing. Bolting a `-ffreestanding` compile of
the current header would fail on the first `#include <stdio.h>`
and, if stubbed through, would silently change semantics
(print, files, time, errors all become undefined). That is
exactly the fake PASS this project refuses. The numeric core
is the one part that is already close: a program using only
numbers and the array pack (`docs/ml.md`) touches malloc/free
and libm, and its buffers are explicitly budgeted — but
"close" is not a target.

## What would unlock it (in order)

1. A declared **subset profile** in `TARGETS.md`: which
   builtins exist (numeric + arrays + explicit output hook),
   which are compile-time rejected, heap = static arena of a
   declared size, allocation failure = defined error, no GC
   pauses because no tracing collector in the profile.
2. A freestanding runtime header implementing that profile
   (own string/memory helpers, no hosted includes), sharing
   the front-end so the language does not fork.
3. Evidence on a real target: cross-compile with an ARM
   bare-metal toolchain (absent here, see `docs/mobile.md`),
   run under qemu or on hardware, measure worst-case loop
   latency and footprint, and add the profile to the parity
   corpus as its own column.

Until those exist, embedded/realtime stays **not covered** in
`COVERAGE.md`. For soft-realtime hosted use (a Linux board, a
Raspberry Pi-class device), NOD3 already runs as a normal
hosted program — ~1 ms startup, small exe, deterministic
cooperative tasks (`docs/task.md`) — with GC pauses in the
tens of milliseconds under churn as the declared price.

## Blocco 8 update (2026-12-12): arena profile, no GC

The subset contract this document asked for now exists, scoped
honestly to hosted targets (Linux/musl/glibc, ARM64 included —
see `docs/mobile.md`):

- **Declared subset**: core language + print/args/time/sleep/
  `try_parse_int`/`memory_used`/`gc()` (defined no-op returning
  0). `tools/nod3_embedded.py check` rejects by name, in the
  program and every transitive import: file/env/process/stdin/
  network/native/graphics/sqlite/https/poll/array-pack builtins,
  package imports, agent intent; an explicit `capabilities;`
  (none) declaration is required.
- **Arena runtime**: build with
  `-DN3G_EMBEDDED_ARENA_BYTES=N -DN3G_MAX_ALLOC=N` (the checker
  tool's `build` does this): managed memory is one static arena,
  bump-allocated, never freed, never traced — **no GC pauses by
  construction**, auto-GC threshold disabled. Default builds are
  unaffected (everything is inside the ifdef). The price is
  declared: *total lifetime allocation* must fit the arena;
  exhaustion is the defined `memory budget exceeded` runtime
  error, never a crash. That fits numeric/control programs with
  bounded allocation, not churn-heavy scripting.
- **Evidence** (`bench/superare/blocco68_bench.py mobile`,
  `examples/general/embedded_control.n3` PID loop):
  arena 64 KiB, exe 73,184 B (x86_64 dynamic), 1M steps in
  0.24 s wall, RSS ~11.5 MiB (mostly glibc), `memory_used 687`,
  `gc 0`; worst in-program iteration sample 0.31 ms on this
  shared VM (scheduling noise dominates; the collector
  contributes exactly zero). Churn program (200k temporary
  lists): arena build exits 2 with the defined error, GC build
  completes (0.15 s, `memory_used` 9.6 MB) — the tradeoff,
  measured both ways. ARM64 static stripped arena exe:
  925,752 B under qemu, `gc 0`, identical output.

Still not covered, unchanged: bare-metal (no freestanding
header, no ISR/MMIO, f64 numbers), hard realtime deadlines on a
hosted OS, interrupt-driven I/O. Next step if wanted: a
freestanding runtime header for the same declared subset,
sharing the front-end.

## SUPERARE2 blocco 5 update (2026-12-12): freestanding runtime

The freestanding header this document asked for now exists:
`include/nod3_freestanding_runtime.h`, a drop-in replacement for
the hosted runtime for a declared subset, sharing the same
front-end and generated C (the build tool swaps the one include
line and scans the generated `n3g_*` symbols: anything the header
does not implement is a defined build error naming the symbol).

- **Declared subset**: core language (int/num/bool/str/list/map/
  records/closures, recursion <=256, int semantics identical
  including crossing intermediates as IEEE double) + print/str/
  type/assert, pure list/map/string builtins, sqrt/abs/floor/ceil,
  `pow` with integer exponent only (non-integer is the defined
  error "pow: freestanding profile needs integer exponent"),
  args/try_parse_int, monotonic/now_epoch/sleep_ms via board
  hooks, `gc()` defined no-op returning 0, `memory_used()` = arena
  bytes used (accounting differs from hosted: no per-allocation
  header charge, declared). Rejected by name before building, in
  the program and every transitive import
  (`tools/nod3_embedded.py check --freestanding` /
  `build-freestanding`): the blocco-8 forbidden set plus
  transcendental math (sin/cos/tan/asin/acos/atan/atan2/sinh/
  cosh/tanh/log/log10/exp — no libm). The hosted arena profile
  still allows them.
- **No hosted surface**: only C11 freestanding headers
  (`stddef.h`/`stdint.h`/`stdarg.h`), own memcpy/memset/strlen,
  own floor/ceil/trunc/fabs/fmod, and an exact `%.15g` formatter
  (bignum expansion of the binary value, round-half-even at 15
  significant digits) — byte-identical to hosted printf on the
  501-line generated-double corpus and the sensor/parity programs.
  Managed memory is one static arena (`-DN3F_ARENA_BYTES=N`,
  default 64 KiB), bump-allocated, never freed, never traced:
  **GC pause zero by construction**, exhaustion is the defined
  "memory budget exceeded" error (exit 2, same message as hosted).
- **Board contract**: four hooks — `n3f_write`, `n3f_exit`,
  `n3f_now_ns`, `n3f_sleep_ms`. Default hooks are raw Linux
  syscalls (x86_64/aarch64) plus a `_start` reading argc/argv
  from the initial stack: the declared test board. A real board
  defines `N3F_CUSTOM_BOARD`, supplies the hooks and calls the
  generated `main(argc, argv)`. Proof: clang
  `--target=aarch64-unknown-none -ffreestanding` compiles the
  sensor program to a 35,056 B object whose only undefined
  symbols are the four board hooks. No ISR/MMIO model, no
  FPU-less profile (numbers are f64), no linker script/startup
  for a specific MCU: those are board work, declared.
- **Evidence** (`examples/general/embedded_sensor.n3`,
  deterministic simulated sensor, 1M steps, arena 16 KiB;
  `bench/superare/blocco5_bench.py`): freestanding exe
  **25,888 B stripped** vs 71,928 B hosted arena exe (2.8x
  smaller), startup median 0.70 ms, RSS ~11.5 MiB under Linux
  (page tables/kernel, not the arena: `memory_used` 608 B of the
  16 KiB arena), deterministic fields (mean/ring_mean/alarms/
  checksum) identical across freestanding, hosted arena and
  hosted GC builds, `gc 0` freestanding/arena vs 448 hosted GC.
  ARM64 freestanding static exe 68,728 B under qemu, identical
  deterministic output, `gc 0`. Latency histogram in-program:
  ~1,285/1M iterations over 10 us, ~75 over 100 us, ~21 over
  1 ms, worst ~60 ms on this shared VM — scheduling noise
  dominates the tail in every profile (hosted arena showed the
  same); the collector contribution is exactly zero and no
  hard-realtime claim is made on a hosted OS. Churn program
  (200k temporary lists): freestanding arena exits 2 with the
  defined error, as designed.

Still not covered: a specific MCU board port (startup, linker
script, UART hook, interrupt I/O), hard realtime deadlines,
fixed-point/no-FPU. Next step if wanted: one real board
(e.g. Cortex-M via qemu-system or hardware) implementing the
four hooks.
