// NOD3 playground WASI shim (SUPERARE blocco 10).
// Minimal wasi_snapshot_preview1 host written for this repo: no
// external dependency, runs in the browser and under Node (the Node
// run is the headless proof in tests/superare_tooling_integration.py).
// Scope, declared: argv, stdin bytes, stdout/stderr capture, clocks,
// proc_exit, sleep via poll_oneoff busy-wait capped at 5 s. No
// filesystem (path_* -> NOENT, no preopens), no sockets/processes:
// that matches the WASI boundary in LLM_SPEC.md. Programs are
// precompiled .wasm demos; recompiling edited source in the browser
// would need nod3c + a C->wasm compiler in the page (next step).
"use strict";

function makeWasi(args, stdinText, out) {
  const enc = new TextEncoder();
  const dec = new TextDecoder();
  const argv = ["program"].concat(args || []);
  const argvBytes = argv.map((a) => enc.encode(a));
  let stdin = enc.encode(stdinText || "");
  let stdinPos = 0;
  let memory = null;
  const BADF = 8, NOENT = 44, NOSYS = 52, ESPIPE = 70;
  const view = () => new DataView(memory.buffer);
  const bytes = () => new Uint8Array(memory.buffer);

  const wasi = {
    args_sizes_get(argcPtr, bufSizePtr) {
      const v = view();
      v.setUint32(argcPtr, argv.length, true);
      v.setUint32(bufSizePtr,
        argvBytes.reduce((n, b) => n + b.length + 1, 0), true);
      return 0;
    },
    args_get(argvPtr, bufPtr) {
      const v = view(); const mem = bytes();
      let p = bufPtr;
      argvBytes.forEach((b, i) => {
        v.setUint32(argvPtr + i * 4, p, true);
        mem.set(b, p); p += b.length; mem[p++] = 0;
      });
      return 0;
    },
    environ_sizes_get(countPtr, sizePtr) {
      const v = view();
      v.setUint32(countPtr, 0, true); v.setUint32(sizePtr, 0, true);
      return 0;
    },
    environ_get() { return 0; },
    clock_time_get(id, _precision, resultPtr) {
      const ns = id === 0
        ? BigInt(Date.now()) * 1000000n
        : BigInt(Math.round(performance.now() * 1e6));
      view().setBigUint64(resultPtr, ns, true);
      return 0;
    },
    fd_close(fd) { return fd <= 2 ? 0 : BADF; },
    fd_fdstat_get(fd, buf) {
      if (fd > 2) return BADF;
      const v = view();
      v.setUint8(buf, 2); // character device
      v.setUint16(buf + 2, 0, true);
      v.setBigUint64(buf + 8, 0xffffffffffffffffn, true);
      v.setBigUint64(buf + 16, 0xffffffffffffffffn, true);
      return 0;
    },
    fd_fdstat_set_flags(fd) { return fd <= 2 ? 0 : BADF; },
    fd_prestat_get() { return BADF; }, // no preopens: ends the scan
    fd_prestat_dir_name() { return BADF; },
    fd_read(fd, iovs, iovsLen, nreadPtr) {
      if (fd !== 0) return BADF;
      const v = view(); const mem = bytes();
      let total = 0;
      for (let i = 0; i < iovsLen && stdinPos < stdin.length; i++) {
        const ptr = v.getUint32(iovs + i * 8, true);
        const len = v.getUint32(iovs + i * 8 + 4, true);
        const n = Math.min(len, stdin.length - stdinPos);
        mem.set(stdin.subarray(stdinPos, stdinPos + n), ptr);
        stdinPos += n; total += n;
      }
      v.setUint32(nreadPtr, total, true);
      return 0;
    },
    fd_readdir() { return BADF; },
    fd_seek(fd) { return fd <= 2 ? ESPIPE : BADF; },
    fd_write(fd, iovs, iovsLen, nwrittenPtr) {
      if (fd !== 1 && fd !== 2) return BADF;
      const v = view(); const mem = bytes();
      let total = 0; const chunks = [];
      for (let i = 0; i < iovsLen; i++) {
        const ptr = v.getUint32(iovs + i * 8, true);
        const len = v.getUint32(iovs + i * 8 + 4, true);
        chunks.push(mem.slice(ptr, ptr + len));
        total += len;
      }
      const text = chunks.map((c) => dec.decode(c)).join("");
      if (fd === 1) out.stdout += text; else out.stderr += text;
      v.setUint32(nwrittenPtr, total, true);
      return 0;
    },
    fd_sync(fd) { return fd <= 2 ? 0 : BADF; },
    fd_datasync(fd) { return fd <= 2 ? 0 : BADF; },
    sched_yield() { return 0; },
    random_get(buf, len) {
      const mem = bytes();
      for (let i = 0; i < len; i++) mem[buf + i] = (Math.random() * 256) | 0;
      return 0;
    },
    path_create_directory() { return NOENT; },
    path_filestat_get() { return NOENT; },
    path_open() { return NOENT; },
    path_remove_directory() { return NOENT; },
    path_rename() { return NOENT; },
    path_link() { return NOENT; },
    path_readlink() { return NOENT; },
    path_symlink() { return NOENT; },
    path_filestat_set_times() { return NOENT; },
    fd_advise() { return NOSYS; },
    fd_allocate() { return NOSYS; },
    fd_filestat_get() { return BADF; },
    fd_filestat_set_size() { return NOSYS; },
    fd_filestat_set_times() { return NOSYS; },
    fd_pread() { return BADF; },
    fd_pwrite() { return BADF; },
    fd_renumber() { return NOSYS; },
    sock_recv() { return NOSYS; },
    sock_send() { return NOSYS; },
    sock_shutdown() { return NOSYS; },
    sock_accept() { return NOSYS; },
    path_unlink_file() { return NOENT; },
    poll_oneoff(inPtr, outPtr, nsubs, neventsPtr) {
      const v = view();
      let waitMs = 0;
      for (let i = 0; i < nsubs; i++) {
        const sub = inPtr + i * 48;
        const type = v.getUint8(sub + 8);
        if (type === 0) { // clock subscription
          const timeout = v.getBigUint64(sub + 24, true);
          const flags = v.getUint16(sub + 40, true);
          let ms;
          if (flags & 1) { // absolute (monotonic ns)
            ms = Number(timeout) / 1e6 - performance.now();
          } else {
            ms = Number(timeout) / 1e6;
          }
          waitMs = Math.max(waitMs, Math.min(Math.max(ms, 0), 5000));
        }
      }
      if (waitMs > 0) { // declared: busy-wait, capped (no Atomics on main thread)
        const end = performance.now() + waitMs;
        while (performance.now() < end) { /* spin */ }
      }
      for (let i = 0; i < nsubs; i++) {
        const sub = inPtr + i * 48;
        const ev = outPtr + i * 32;
        v.setBigUint64(ev, v.getBigUint64(sub, true), true);
        v.setUint16(ev + 8, 0, true);
        v.setUint8(ev + 10, v.getUint8(sub + 8));
        v.setBigUint64(ev + 16, 0n, true);
        v.setUint16(ev + 24, 0, true);
      }
      v.setUint32(neventsPtr, nsubs, true);
      return 0;
    },
    proc_exit(code) {
      const e = new Error("proc_exit");
      e.__nod3_exit = code;
      throw e;
    },
  };
  return {
    imports: { wasi_snapshot_preview1: wasi },
    bind(instance) { memory = instance.exports.memory; },
  };
}

async function runWasm(wasmBytes, args, stdinText) {
  const out = { stdout: "", stderr: "" };
  const host = makeWasi(args, stdinText, out);
  const { instance } = await WebAssembly.instantiate(wasmBytes, host.imports);
  host.bind(instance);
  let exit = 0;
  try {
    instance.exports._start();
  } catch (e) {
    if (e && typeof e.__nod3_exit === "number") exit = e.__nod3_exit;
    else { out.stderr += String(e && e.message || e); exit = null; }
  }
  return { exit, stdout: out.stdout, stderr: out.stderr };
}

if (typeof module !== "undefined") {
  module.exports = { makeWasi, runWasm };
}
