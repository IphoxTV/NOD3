# Threads (thread pack)

Real OS threads running NOD3 code in parallel — `pthread` on POSIX,
`CreateThread` on Windows. This is the parallel counterpart of the
cooperative tasks in `docs/task.md` (`std/task.n3`, single thread,
deterministic): use tasks for interleaving, threads for CPU-bound
speedup on multiple cores.

```nod3
import "std/thread.n3";
capabilities thread;

fn fib(n: int) -> int {
    if (n <= 1) { return n; }
    return fib(n - 1) + fib(n - 2);
}
fn main() -> int {
    let r: map = thread_map(fn(n: int) -> int { return fib(n); },
                            [27, 27, 27, 27], 4);
    print(r["ok"], r["value"]);   # true [196418, 196418, 196418, 196418]
    return 0;
}
```

## Surface

Builtins (all return result maps `{ok, value, error}`, never throw
for expected failures); `std/thread.n3` wraps them with the same
names minus `try_`:

| builtin | value on success |
|---|---|
| `try_thread_spawn(f, arg)` | thread id (int) |
| `try_thread_join(id, timeout_ms)` | worker result |
| `try_thread_cancel(id)` | nil |
| `try_thread_channel(capacity)` | channel id (int), capacity 1..1024 |
| `try_thread_send(ch, v, timeout_ms)` | nil |
| `try_thread_recv(ch, timeout_ms)` | received value |
| `try_thread_close(ch)` | nil (idempotent; queued values drain) |

`timeout_ms` is `-1` (wait forever) or `0..86400000`. A timed-out
join/send/recv returns error `"timeout"` and loses nothing: the
thread stays joinable, the value stays unsent/unreceived. With
`-1` a deadlock is possible by program design (everyone waiting on
an empty channel); it is not detected — use finite timeouts where
that matters. `thread_map(f, xs, workers)` in the wrapper runs
`f` over `xs` with at most `workers` (1..64) threads at a time and
returns results in input order.

Capability: `capabilities thread;` in the root file is required —
legacy full access does not cover spawning threads, and
`intent agent` refuses the `thread` capability (a worker would
escape the ops/time budgets). Both backends: General C11
(pthread/CreateThread) and PE64 IR79 (Blocco C, 2026-12-13:
freestanding thread blob `src/nod3_ir90_thread_blob.c`,
CreateThread/SRW/condition-variable/TLS imports emitted only
when a thread builtin is used, same copy/channel/cancel
semantics; declared differences are the generic
`worker_error: runtime error` message and cancellation checked
at function entries and IR labels instead of every statement —
TARGETS.md divergence 9). PE64 evidence is the Unicorn emulator
with a cooperative guest-thread scheduler
(`tests/parity/pe64_emu_parity.py` cases `thread_pack`,
`thread_channel`, `thread_copy_cancel`, `thread_worker_error`,
all `identical`): that proves the blob logic and WinAPI surface,
not true parallel execution, preemption, or real Windows, which
remains unverified. CI47 (2026-12-13) proved the gap matters:
real Windows faulted 0xC0000005 on all four thread cases while
the emulator passed, because the thread blob was emitted at an
unaligned RVA and its init `movdqa` loaded a .rodata.cst16
constant (Unicorn does not enforce movdqa alignment). Every
freestanding blob is now emitted 16-byte aligned
(`n43_align_blob16`) and the emulator harness scans emitted PEs
for unaligned RIP-relative movdqa/movaps targets. WASI / the embedded-arena profile return
`thread_unavailable`. POSIX generated C carries a
`NOD3-LINK: pthread` marker; `tools/nod3.py` adds `-pthread`, and
manual compiles need it too. Windows needs nothing extra.

## Memory model: copies, not shared heap

There is no shared mutable heap between threads. That is the design,
not a limitation to work around:

- A worker runs a 1-argument `fn` value on a **deep copy** of its
  captured environment and of the argument. Captured `var` cells are
  copied too: worker writes to a capture are invisible to the
  spawner, and spawner writes after spawn are invisible to the
  worker (snapshot semantics).
- The result is deep-copied back on join; channel values are
  deep-copied on send. Aliasing inside a copied value is not
  preserved (shared sublists become separate copies).
- Copyable values: `nil`, `num`, `bool`, `str`, `list`, `map`,
  nested to depth 64 and 1,000,000 nodes. `fn` and record values,
  cycles (caught by the depth cap), and oversized values are
  defined errors: `thread_value_unsupported:fn`,
  `thread_value_unsupported:record`, `thread_value_too_deep`,
  `thread_value_too_large`.
- Handles are plain ints: copying a socket/file handle number into
  a worker copies the number, and the OS resource behind it is
  shared. The memory model does not extend to OS resources.

## Errors, cancellation, limits

- A runtime error in a worker (type error, division by zero,
  recursion depth, assertion, memory budget) does not kill the
  process: join returns `ok:false, error:"worker_error: <message>"`.
  The same error in the main thread keeps the usual behaviour
  (message, trace, exit 2).
- Cancellation is cooperative: `try_thread_cancel` sets a flag the
  worker checks at statement boundaries and function entries; the
  join result is then `error:"cancelled"`. A worker blocked in a
  channel send/recv or `sleep_ms` notices only when it next runs a
  statement. There is no forced thread kill.
- At most 64 workers alive at once (`thread_limit`) and 64 channels
  (`channel_limit`). Workers may spawn and join workers (nested
  parallelism counts against the same cap); joining yourself is
  `thread_join_self`. Unknown or already-joined ids are
  `unknown_thread` / `unknown_channel`; malformed ids and timeouts
  are `invalid_thread` / `invalid_channel` / `invalid_timeout`.
- Returning from `main` **waits** for spawned workers (their
  results are discarded if never joined). `exit()` from the main
  thread terminates the process immediately, workers included.
  `exit()` and `read_stdin()` inside a worker are runtime errors
  (captured as `worker_error: ...`).

## What is not thread-safe, declared

- The collector is **paused while any worker is alive**: a worker
  may hold a value unrooted in a C local between operations, so
  freeing then could be a use-after-free. `gc()` during that window
  is a defined no-op returning 0; collection resumes at the next
  safepoint after the last worker finishes. The 64 MiB allocation
  budget still bounds total allocation across all threads, so a
  long allocation-heavy parallel section can hit
  `worker_error: memory budget exceeded` where the sequential
  program would have collected and continued. CPU-bound workers
  that allocate little are unaffected.
- Builtins with process-global tables are defined errors
  (`thread_unsafe_builtin`) inside a worker: the `try_tcp_*` family,
  `try_poll`, `try_claim_file_lock`. `try_run` and `try_set_env`
  are the same error while any worker is alive (fork and the env
  table are not safe then), from any thread. File I/O, `env`,
  time, `sleep_ms`, `print` (whole lines are atomic) work in
  workers. `args()` returns a fresh copy per call in thread
  programs, so mutating it is thread-local.
- The other capability packs — native FFI, HTTPS, SQLite, graphics,
  dense arrays — keep process-global state and **cannot be combined
  with threads**: the frontend refuses a program that uses both, by
  name, at compile time.
- Programs that do not use `try_thread_*` pay nothing: no TLS, no
  locks, no `-pthread`.

Evidence: `tests/sistema_thread_integration.py` (semantics, copy
isolation, channel/cancel/timeout, stress, TSan/ASan builds) and
`bench/sistema_thread/` (parallel speedup vs the same program
sequential). Measured 2026-12-13 on the shared 4-vCPU build cell
(1.5 CPU quota, load ~2.1 from parallel work): 8 x fib(29) through
`thread_map` with 4 workers, 9 interleaved rounds, seq min 29.8 ms
vs par min 14.7 ms = 2.02x (median 1.54x); the ceiling here is the
cell quota, not the pack. TSan and ASan/UBSan builds of a parallel
channel+join program run clean in the integration test.
