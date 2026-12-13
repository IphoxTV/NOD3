# Cooperative tasks (M14 Blocco B): `std/task.n3`

Concurrency without threads and without new syntax: tasks are
step functions on one scheduler, in the same single-threaded model
as the Blocco A event loop (`docs/event.md`), which stays the I/O
readiness surface. Pure NOD3: both backends run it, no capability
needed, no new builtins. For real parallel execution on multiple
cores (CPU-bound speedup, copy-based memory model) see the thread
pack, `docs/thread.md` / `std/thread.n3` (both backends,
`capabilities thread;`).

```nod3
import "std/task.n3";
fn main() -> int {
    var spec: map = map();
    set(spec, "name", "worker");
    set(spec, "fn", fn(ctx: map) -> map {
        if (ctx["step"] == 1) { return task_sleep(100); }
        return task_done(42);
    });
    let r: map = run_tasks(list(spec), map());
    print(r["value"]["results"]["worker"]);   // 42, virtual t=100ms
    return 0;
}
```

## Model

A task is `{name: str, fn: fn, deadline_ms?: int, on_cancel?: fn}`.
Each call of `fn(ctx)` is one cooperative step; the returned
instruction decides what happens next:

- `task_yield()` — run again after the other ready tasks.
- `task_sleep(ms)` — wake after `ms` (0 = yield).
- `task_wait(channel, timeout_ms)` — wake on a message
  (`ctx["wake"] == "message"`, `ctx["value"]` is the message) or
  after the timeout (`"timeout"`; 0 = wait forever).
- `task_done(value)` — finish; value lands in `results[name]`.

`ctx` persists per task: `{id, name, step, now_ms, wake, value,
cancelled, state, channels}`. Keep your own state in `ctx["state"]`
or in captured variables. `channel_send(ctx, name, value) -> bool`
queues a message (false at the 100000-message cap: backpressure is
visible, never silent growth); `channel_recv_now(ctx, name)` is the
non-blocking receive. Messages sent by a step wake waiters promptly,
even while other tasks are ready, so a yielding spinner cannot
starve a consumer.

Scheduling is deterministic round-robin over a ready queue in spawn
order; sleepers live in a binary heap. **Virtual time is the
default**: when nothing is runnable the clock fast-forwards to the
next timer, so 1000 sleeps of up to 500 ms complete with no wall
time and always in the same order — timers become testable.
`options {"realtime": true}` wakes sleepers by the monotonic clock
instead (the web server's background tasks use this).

Cancellation is defined, never a silent kill: a spec `deadline_ms`
or `task_cancel(ctx, name)` from another task cancels the task; it
is never stepped again and its optional `on_cancel(ctx)` runs once
with `ctx["cancelled"] == true`.

Failure is defined too:

- every live task waiting on an empty channel with no timer pending
  is `deadlock:<names>`, naming the waiters — never a hang;
- `options max_steps` (default 1000000) is the watchdog:
  `step_budget_exceeded`; `max_ms` (default 3600000) gives
  `time_budget_exceeded`;
- a malformed spec/instruction is `invalid_task` /
  `invalid_instruction` / `invalid_option` / `too_many_tasks`
  (at most 10000 tasks, unique names);
- a runtime error inside a task propagates like any call (the
  language has no try/catch; expected failures are result maps).

`run_tasks(tasks, options) -> map`, value `{completed, cancelled,
steps, now_ms, results, order, cancelled_names}`. Incremental use:
`task_new(tasks, options)` then `task_run_slice(scheduler, budget)`
runs at most `budget` steps and returns `{done, ...}`; in realtime
mode a slice returns instead of sleeping, which is how
`std/web.n3` interleaves background tasks with socket polls.
Watcher idiom: `run_watch(cycles, interval_ms, fn(cycle) -> bool)`
runs the work closure once per cycle as a realtime task beside a
heartbeat ticking every `max(interval_ms/2, 1)` ms (false stops
early; result value `{tick, cycles}`), so automation programs do
not hand-write step functions or shared-state maps.

Limits, honestly: no preemption (a step that loops forever blocks
the scheduler; the step budget cannot interrupt a single step), no
parallelism, no async I/O inside a task (wait on channels fed by
the event loop or the web server), results are in-memory only.

## Step debugger + replay (`std/task_debug.n3`)

`task_debug_new(tasks, options)` wraps the incremental scheduler;
`task_debug_step(dbg)` runs one budget-1 slice and records
`{slice, steps, now_ms, completed, cancelled, done,
last_completed}`; `task_debug_run_until(dbg, name)` is a breakpoint
on task completion; `task_debug_trace/serialize` expose the trace;
`task_debug_replay(factory, options)` builds fresh specs twice via
the factory, runs both, and compares serialized traces (virtual
time makes them identical; realtime mode is non-deterministic by
definition). Declared limits: cooperative steps, not source lines;
no variable inspection beyond what tasks put in `ctx/state`.
Evidence: `tests/superare_tooling_integration.py` (breakpoint at
step 4 t=0, virtual jump to t=100, replay identical,
`debug_finished` after done).

## Evidence and measured advantage

`tests/m14_blocco_b_integration.py`: 1000 timers in virtual time,
producer/consumer channel, deadline + requested cancellation with
hook, deadlock naming the waiter, step-budget watchdog, invalid
instruction, wait timeout. `bench/m14_blocco_b_bench.py`, local
Linux 2026-12-12:

| | wall | notes |
|---|---|---|
| NOD3 1000 tasks x 10 yields | 58 ms in-process (0.10 s whole process incl. the timer run below) | 40 source lines, 164 KB exe |
| Python asyncio, same yields | 0.12 s whole process | 10 source lines |
| NOD3 1000 virtual timers ≤500 ms | 32 ms wall, `now_ms` 499 | deterministic order |
| Python asyncio timers | sleeps in real time (~0.5 s) | different semantics, declared |

Python is shorter to write — asyncio is a mature surface and this
module does not claim otherwise. The advantages here are the ones
the language is built on: no interpreter to ship, deterministic
virtual-time tests, defined deadlock instead of a hung process, and
the same code on both backends with no capability grant at all.
