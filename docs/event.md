# Event loop (M14): `std/event.n3` + `try_poll`

One loop, three ingredients: **timers, I/O readiness, `fn`
callbacks**. No threads, no async/await syntax, no channels — the
loop is a stdlib function over one new builtin, so the language core
does not grow a concurrency model it then has to defend everywhere.

```nod3
import "std/event.n3";
capabilities network;
fn main() -> int {
    var timers: list = list();
    var t: map = map();
    set(t, "delay_ms", 100);
    set(t, "fn", fn(e: map) -> nil { print("tick"); return nil; });
    push(timers, t);
    let r: map = event_loop(timers, list(), 1000);
    print(r["value"]["fired"]);
    return 0;
}
```

- `event_loop(timers, watches, max_ms) -> map`
  - `timers`: list of `{delay_ms: int 0..3600000, fn: fn}`, one-shot
    from loop start, fired in registration order when due.
  - `watches`: list of `{handle: int, fn: fn}`, `try_tcp_*` handles
    (client or listener), at most 16.
  - `max_ms`: int 1..3600000 overall deadline. The loop ends when no
    timers remain and no watches are registered, or at `max_ms`;
    watches alone therefore run until `max_ms`.
  - Value `{fired, ready, elapsed_ms}`; errors `invalid_event`,
    `invalid_timeout`, plus `try_poll` errors.
- Callbacks receive one event map: `{kind: "timer"}` or
  `{kind: "io", handle: int}`. Readiness is **level-triggered**: a
  watch whose callback does not recv/accept fires again next cycle
  (the `select`/`poll` contract). Per cycle, I/O callbacks run in
  watch order, then due timers. A runtime error in a callback
  propagates like any call. Single-threaded: a slow callback delays
  the rest (declared; no preemption).
- Builtin underneath: `try_poll(handles, timeout_ms)` → result map
  whose value is the list of readable handles (empty on timeout);
  `timeout_ms` 0..600000, 0 = immediate check. Errors:
  `invalid_handle`, `invalid_timeout`, `network_unsupported` (WASI),
  `poll_failed`. Requires `network` when capabilities are declared.
  General C11 only (PE64 rejects `try_poll` at compile time,
  declared divergence).

Evidence: `tests/m14_packs_integration.py` (two timers + TCP accept
watch, order asserted) and `examples/general/native_packs.n3`.
