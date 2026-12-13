# Thread allocator race: PE64 managed allocator (head/used)

Status: fixed 2026-12-13 in the allocator emitter
(`n44_allocate_thread` in `src/nod3_ir44_gc.h`, gated on
`c->thread_enabled`), including the concat `F34_COUNT` scratch
below. The file-I/O `F34_COUNT` scratch was fixed the same day
(per-thread stack slot, see "Adjacent findings"), and
`docs/thread.md` now declares the fix and the real residuals.

Evidence and fix design for the known race in the PE64 managed
allocator when thread-pack workers allocate concurrently. The
General C11 backend does not have it (the registry and the charged
total are under the allocator mutex in `n3g_malloc`); the two
unlocked budget reads that did exist there (`try_read_text`,
`try_read_bytes`) were fixed with a locked snapshot and are covered
by a TSan regression in `tests/sistema_thread_integration.py`.

## The defect (PE64)

`n44_allocate` (`src/nod3_ir44_gc.h`) is emitted inline at every
managed allocation site, including inside worker functions and the
thread blob's alloc callback. Its shared-state updates are plain
read-modify-write sequences:

```
r10 = [F36_USED]; r10 += charged; if (r10 > budget) fail;
block = HeapAlloc(charged);
block->next = [F43_HEAD]; [F43_HEAD] = block;
r10 = [F36_USED]; r10 += charged; [F36_USED] = r10;
```

With two workers (or a worker and main) allocating at once:

- both read the same `F43_HEAD`, both store their block as the new
  head: one block is orphaned from the allocation list. It is
  never swept by the GC (leak), and its charge is lost with it;
- both read the same `F36_USED` and store back `used + charged`:
  one charge is lost, so `memory_used()` undercounts and the
  64 MiB budget can be overshot by racing allocations whose
  pre-check read a stale total.

The GC sweep itself is not the racer: it runs only when the thread
state `pending` counter is 0 (no slot/channel), i.e. no worker is
alive. The damage is done before that, in the list the sweep later
trusts.

## Evidence: `model.c`

The PE64 executable cannot run on the Linux cell, and the Unicorn
emulator's cooperative guest-thread scheduler never preempts inside
the allocator sequence, so neither can exhibit the race. `model.c`
reproduces the exact emitted load/store sequence (volatile globals,
so every access is a real load/store like the emitted `mov`s) on
real pthreads, 8 threads x 200,000 allocations of 64 charged bytes
against the 64 MiB budget, next to the atomic sequence below.

```
gcc -O2 -std=c11 -Wall -Wextra model.c -o /tmp/model -pthread
/tmp/model
```

Measured 2026-12-13 (shared cell), four runs; the plain sequence
varies with scheduling, the atomic one is exact every run:

```
plain   allocated=1289057 reachable=994434  lost=294623 used=67109120 charged=82499648 used_shortfall=15390528
plain   allocated=1175658 reachable=984337  lost=191321 used=67109056 charged=75242112 used_shortfall=8133056
plain   allocated=1106365 reachable=858758  lost=247607 used=67109120 charged=70807360 used_shortfall=3698240
plain   allocated=1119336 reachable=1044160 lost=75176  used=67109120 charged=71637504 used_shortfall=4528384
atomic  allocated=1048576 reachable=1048576 lost=0 used=67108864 charged=67108864 used_shortfall=0
```

Reading: the plain sequence allocated 70.8-82.5 MB of charged
memory against a 64 MiB budget (overshoot up to ~15.4 MB in these
runs), lost 75k-295k blocks from the head list (7-23%), and left
`used` undercounting the true charge by 3.7-15.4 MB. The atomic
sequence stops exactly at the cap with every block reachable.

## The fix (allocator emitter, not the thread pack)

Implemented as designed: gate on `c->thread_enabled` inside
`n44_allocate` so non-thread programs keep the current bytes
exactly; thread programs emit (via `n44_allocate_thread`):

1. Reserve the charge atomically, with rollback:
   `mov r10,[rsp+0x38]` / `lock xadd [F36_USED],r10`
   (`F0 4C 0F C1 15 <disp32>`), then `old + charged > budget`
   jumps to a rollback stub (`neg` the charge, `lock xadd` it
   back) before the existing failure jump. Pre-check
   `charged > budget` before reserving so `old + charged` cannot
   overflow (transient reservations are bounded by
   threads x budget). The agent-budget branch is unreachable in
   thread programs (the frontend refuses `intent agent` with the
   `thread` capability), but the same rollback stub must precede
   its patch jump if that ever changes. `GetProcessHeap` /
   `HeapAlloc` failure paths likewise roll the charge back before
   failing, so a worker `memory budget exceeded` / OOM leaves
   `used` exact.
2. Publish the block with a CAS loop after writing its charged
   size: `mov rax,[F43_HEAD]` / `mov [r11],rax` /
   `lock cmpxchg [F43_HEAD],r11` (`F0 4C 0F B1 1D <disp32>`) /
   `jne` back. `r11` (new block) and `r12` (caller-preserved) are
   untouched by the loop; `rax` is the expected head and is
   reloaded each iteration.
3. Drop the trailing plain `used` read-modify-write (the charge
   was already reserved in step 1).

That is the sequence `model.c` validates. It could not be applied
from the thread pack: allocation sites are emitted inline by
`n44_allocate` callers all over the backend, and the blob's alloc
callback is only one of them, so serializing blob allocations
would have left worker-vs-worker and worker-vs-main inline
allocations racing. Rollback stubs sit after the success path
(jumped over) and re-enter the shared failure target (or the
agent-budget patch) after subtracting the charge; `[rsp+0x38]`
still holds it because rsp is unchanged across the API calls.
No ABA on the head CAS: blocks are unlinked/freed only by the
sweep, which runs only when no worker is alive.

Verification (2026-12-13, Linux cell, unified compiler built via
the `bench/superare/pe64_stub` windows.h stub): PEs emitted
before/after the change are byte-identical for non-thread
programs (parity cases `print_single_multi`, `collections_record`,
`strings_split_join`, `growth_containers`, `gc_cycle`,
`file_roundtrip`, a concat/list program, and the agent example
`examples/public/04_agent.n3`), and differ for thread programs.
Disassembly of a thread allocation site shows exactly the
sequence above (38 sites in the probe program: 76 `lock xadd`
reserve+rollback, 38 `lock cmpxchg`, 38 `neg`). The dirty-stack
Unicorn emulator (which also scans for unaligned movdqa/movaps
targets, CI47) passes the four thread parity cases plus the new
`thread_alloc_concat` case: four workers and main concatenating
concurrently, then a worker crossing the 64 MiB budget
(`worker_error`, `memory_used() <= 67108864` afterwards — the
rollback leaves the total exact), `gc()`, and a final concat.
The emulator's cooperative scheduler still cannot exhibit true
preemption inside the sequence; that part rests on `model.c`
plus the emitted-bytes inspection. Real Windows remains the
unverified leg, as for the rest of the thread pack.

## Adjacent findings (same boundary)

- Fixed with the allocator: `n44_heap_concat` kept the result
  length in the global `F34_COUNT` scratch across the allocation
  call, so concurrent workers concatenating (or doing file I/O)
  could store each other's length. In thread programs the length
  now lives in the call's io frame at `[rsp+0x30]` (the allocator
  uses `[rsp+0x38]` and its API calls take no stack arguments),
  private to the thread's stack; non-thread bytes unchanged.
- Fixed 2026-12-13 (follow-up): the same `F34_COUNT` scratch was
  the WinAPI bytes-read/written out-param in the file-I/O emitters
  (`nod3_ir64`/`nod3_ir65` text, `nod3_ir84` bytes, `nod3_ir67`
  stdin, `nod3_ir71` atomic write), which are not io-locked in
  thread programs (only `try_list_dir` and print are): two workers
  doing file I/O concurrently, or main vs a worker, could clobber
  each other's count and corrupt the length/truncation check. Root
  fix, same trick as concat: in thread programs the count lives at
  `[rsp+0x30]` in the caller's io frame (`n64_count_arg` /
  `n64_mov_eax_from_count` in `nod3_ir64`, used by all five
  emitters; 10 call sites). Slot audit per site: arg5 (NULL
  overlapped) is at `[rsp+0x20]`, callee shadow space is
  `[rsp..rsp+0x1f]`, path/temp/buffer areas start at `[rsp+64]`,
  CreateFile's stack args at `0x20/0x28/0x30` are dead before the
  count pointer is set, and `read_stdin`'s overflow probe byte at
  `[rsp+0x38]` does not collide. The count is read back
  immediately after the call at every site. Non-thread bytes are
  unchanged (helper emits the historical sequence; verified
  byte-identical PEs before/after for `file_roundtrip`,
  `binary_bytes`, `stdin_echo`, `unicode_file_ops`,
  `print_single_multi`, `assert_failure`, `collections_record`,
  `gc_cycle`, `thread_alloc_concat`, and a program exercising
  every file-I/O site including atomic write and `read_stdin`).
  New parity case `thread_file_io`: four workers and main doing
  concurrent file I/O on distinct files (text read/write/append,
  try_ text, bytes crossing the 8192-byte flush boundary, atomic
  write), main `read_stdin()` while workers are alive, concat,
  print and assert; dirty-stack emulator (with the movdqa/movaps
  alignment scan) and General both PASS, as do the other five
  thread cases and the non-thread file/print cases. Unified
  compiler builds with GCC and Clang via the `pe64_stub` and both
  emit the identical `thread_file_io` PE. The emulator scheduler
  is still cooperative, so true preemption inside the sequence
  rests on the slot being private stack state, not on the run.
- Full `F34_COUNT` audit (2026-12-13, every use in `src/`):
  concat (stack slot, above); file I/O (stack slot, above);
  print family (`nod3_ir72` multi-print, `nod3_ir35`
  `n35_print`/`n35_write_bytes`, `nod3_ir53` collection print,
  `nod3_ir43` empty print) — every entry is under the blob print
  lock in thread programs (`N3B_PRINT`, `I31/I38_PRINT`,
  `I35_PRINT_TEXT` dispatch; `n43_print_value` has no caller);
  `assert` failure message
  (`nod3_ir72` stderr writers) was the one unlocked user and now
  shares the print lock in the `nod3_ir43` dispatch (a failing
  assert in a worker releases it via the blob's `worker_cleanup`
  `print_held` path; in main the process exits); legacy profiles
  (`nod3_ir34` state load/save, `nod3_ir35`/`nod3_ir36` text/heap
  machines) have no thread spawn, so the scratch is
  single-threaded there. No other `F34_COUNT` user exists.
- `memory_used()` and the auto-GC threshold read `F36_USED` with a
  plain aligned load: atomic on x86-64, possibly stale, and it
  transiently includes in-flight reservations (including one
  about to roll back). Acceptable once charges themselves are
  atomic; the value is exact whenever no allocation is in flight.
