#!/usr/bin/env python3
"""Fronte C: PE64 IR79 parity under the dirty-stack Unicorn emulator.

Runs selected manifest cases on BOTH backends and compares stdout
(CRLF-normalized), exit code and declared files:
  * General C11 via tests/parity/run_parity.py (the oracle), and
  * the IR79 PE64 executable under the emulator from
    tests/superare2_pe64_agent_integration.py (dirty 0xAA stack and
    heap, virtual filesystem/env/clock), extended here with the
    WinAPI-W file surface (CreateFileW/MoveFileExW/DeleteFileW/
    MultiByteToWideChar, strict UTF-8) and a winsqlite3.dll test
    double: LoadLibraryExA only accepts the System32 winsqlite3.dll
    path with LOAD_LIBRARY_SEARCH_SYSTEM32, and the sqlite3_*
    entry points forward to the host libsqlite3 via ctypes (the
    same library the General pack loads on Linux). The guest
    authorizer callback cannot be re-entered from a host callback
    inside a Unicorn hook, so the double installs a host authorizer
    implementing the identical deny rules (ATTACH with a file,
    DETACH, load_extension); the guest callback itself is simple
    freestanding C in src/nod3_ir88_pack_blob.c.

This is emulator evidence only: it does not prove execution on real
Windows / real winsqlite3.dll.

Run: PYTHONNOUSERSITE=0 python3 tests/parity/pe64_emu_parity.py [case_id ...]
Default: the Fronte C cases plus their error/audit companions
and the Blocco C thread-pack cases (cooperative guest-thread
scheduler in Emu below; see its docstring for what that does
and does not prove).
Set NOD3_EMU_NO_SQLITE=1 to make winsqlite3.dll absent (defined
sqlite_unavailable path; General side is then not compared).
"""
import ctypes
import importlib.util
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path.home() / ".local/lib/python3.12/site-packages"))


def load_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


agent = load_module("pe64_agent_emu",
                    ROOT / "tests/superare2_pe64_agent_integration.py")
parity = load_module("run_parity", ROOT / "tests/parity/run_parity.py")
from unicorn.x86_const import (UC_X86_REG_RAX, UC_X86_REG_RCX,
                               UC_X86_REG_RDX,
                               UC_X86_REG_R8, UC_X86_REG_R9,
                               UC_X86_REG_RSP)

SQLITE_SYMBOLS = [
    "sqlite3_libversion", "sqlite3_open_v2", "sqlite3_close",
    "sqlite3_prepare_v2", "sqlite3_step", "sqlite3_reset",
    "sqlite3_clear_bindings", "sqlite3_finalize", "sqlite3_exec",
    "sqlite3_free", "sqlite3_errmsg", "sqlite3_busy_timeout",
    "sqlite3_set_authorizer", "sqlite3_changes",
    "sqlite3_last_insert_rowid", "sqlite3_bind_parameter_count",
    "sqlite3_bind_null", "sqlite3_bind_int64", "sqlite3_bind_double",
    "sqlite3_bind_text", "sqlite3_bind_blob", "sqlite3_column_count",
    "sqlite3_column_name", "sqlite3_column_type",
    "sqlite3_column_int64", "sqlite3_column_double",
    "sqlite3_column_text", "sqlite3_column_blob",
    "sqlite3_column_bytes",
]


class SqliteDouble:
    """Host libsqlite3 behind guest-memory marshaling."""

    def __init__(self, emu):
        self.emu = emu
        self.lib = ctypes.CDLL("libsqlite3.so.0")
        self.scratch = {}  # guest addr -> bytes kept alive
        self.authorizer_cb = None
        L = self.lib
        L.sqlite3_libversion.restype = ctypes.c_char_p
        L.sqlite3_open_v2.restype = ctypes.c_int
        L.sqlite3_errmsg.restype = ctypes.c_char_p
        L.sqlite3_column_name.restype = ctypes.c_char_p
        L.sqlite3_column_text.restype = ctypes.c_void_p
        L.sqlite3_column_blob.restype = ctypes.c_void_p
        L.sqlite3_last_insert_rowid.restype = ctypes.c_longlong
        L.sqlite3_column_int64.restype = ctypes.c_longlong
        L.sqlite3_column_double.restype = ctypes.c_double

    def guest_str(self, uc, raw):
        if raw is None:
            return 0
        if isinstance(raw, str):
            raw = raw.encode()
        addr = self.emu.heap_ptr
        size = (len(raw) + 16) & ~15
        self.emu.heap_ptr += size
        uc.mem_write(addr, raw + b"\0")
        self.scratch[addr] = raw
        return addr

    def authorizer(self, _ud, action, arg1, arg2, _db, _trig):
        if action == 24 and arg1:
            return 1
        if action == 25:
            return 1
        if action == 31 and arg2 == b"load_extension":
            return 1
        return 0

    def call(self, uc, name, rcx, rdx, r8, r9, stack_arg):
        emu, L = self.emu, self.lib
        if name == "sqlite3_libversion":
            return emu._ret(uc, self.guest_str(uc, L.sqlite3_libversion()))
        if name == "sqlite3_open_v2":
            path = emu._cstr(uc, rcx)
            db = ctypes.c_void_p()
            rc = L.sqlite3_open_v2(path, ctypes.byref(db),
                                   r8 & 0xffffffff, None)
            uc.mem_write(rdx, struct.pack("<Q", db.value or 0))
            return emu._ret(uc, rc)
        if name == "sqlite3_prepare_v2":
            sql = emu._cstr(uc, rcx if False else rdx)
            nbyte = r8 & 0xffffffff
            if nbyte != 0xffffffff:
                sql = sql[:nbyte]
            stmt = ctypes.c_void_p()
            tail = ctypes.c_char_p()
            rc = L.sqlite3_prepare_v2(
                ctypes.c_void_p(rcx), sql, -1, ctypes.byref(stmt),
                ctypes.byref(tail))
            uc.mem_write(r9, struct.pack("<Q", stmt.value or 0))
            tail_addr = stack_arg(4)
            if tail_addr:
                # tail offset within the SQL text
                off = len(sql)
                if tail.value:
                    # ctypes gives the tail bytes; find its offset by
                    # suffix match (prepare tail is a suffix of sql)
                    tb = tail.value
                    if sql.endswith(tb):
                        off = len(sql) - len(tb)
                uc.mem_write(tail_addr,
                             struct.pack("<Q", rdx + off))
            return emu._ret(uc, rc)
        if name == "sqlite3_exec":
            sql = emu._cstr(uc, rdx)
            err = ctypes.c_char_p()
            rc = L.sqlite3_exec(ctypes.c_void_p(rcx), sql, None, None,
                                ctypes.byref(err))
            out = stack_arg(4)
            if out:
                uc.mem_write(out, struct.pack(
                    "<Q", self.guest_str(uc, err.value) if err.value else 0))
            if err.value:
                L.sqlite3_free(err)
            return emu._ret(uc, rc)
        if name == "sqlite3_free":
            return emu._ret(uc, 0)  # guest scratch / already freed
        if name == "sqlite3_errmsg":
            return emu._ret(uc, self.guest_str(
                uc, L.sqlite3_errmsg(ctypes.c_void_p(rcx))))
        if name == "sqlite3_set_authorizer":
            cb_type = ctypes.CFUNCTYPE(
                ctypes.c_int, ctypes.c_void_p, ctypes.c_int,
                ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p,
                ctypes.c_char_p)
            self.authorizer_cb = cb_type(self.authorizer)
            rc = L.sqlite3_set_authorizer(
                ctypes.c_void_p(rcx), self.authorizer_cb, None)
            return emu._ret(uc, rc)
        if name in ("sqlite3_bind_text", "sqlite3_bind_blob"):
            n = r9 & 0xffffffff
            raw = bytes(uc.mem_read(r8, n)) if n else b""
            fn = getattr(L, name)
            rc = fn(ctypes.c_void_p(rcx), rdx & 0xffffffff, raw, n,
                    ctypes.c_void_p(-1))
            return emu._ret(uc, rc)
        if name == "sqlite3_bind_double":
            # Win64: third argument is a double in xmm2, not r8.
            from unicorn.x86_const import UC_X86_REG_XMM2
            xmm2 = uc.reg_read(UC_X86_REG_XMM2)
            bits = struct.unpack("<d", struct.pack("<Q", xmm2))[0]
            rc = L.sqlite3_bind_double(ctypes.c_void_p(rcx),
                                       rdx & 0xffffffff,
                                       ctypes.c_double(bits))
            return emu._ret(uc, rc)
        if name == "sqlite3_bind_int64":
            rc = L.sqlite3_bind_int64(ctypes.c_void_p(rcx),
                                      rdx & 0xffffffff,
                                      ctypes.c_longlong(
                                          struct.unpack(
                                              "<q",
                                              struct.pack("<Q", r8))[0]))
            return emu._ret(uc, rc)
        if name == "sqlite3_column_name":
            return emu._ret(uc, self.guest_str(uc, L.sqlite3_column_name(
                ctypes.c_void_p(rcx), rdx & 0xffffffff)))
        if name in ("sqlite3_column_text", "sqlite3_column_blob"):
            ptr = getattr(L, name)(ctypes.c_void_p(rcx),
                                   rdx & 0xffffffff)
            if not ptr:
                return emu._ret(uc, 0)
            n = L.sqlite3_column_bytes(ctypes.c_void_p(rcx),
                                       rdx & 0xffffffff)
            raw = ctypes.string_at(ptr, max(n, 0))
            return emu._ret(uc, self.guest_str(uc, raw))
        if name == "sqlite3_column_double":
            val = L.sqlite3_column_double(ctypes.c_void_p(rcx),
                                          rdx & 0xffffffff)
            # Win64: double return in xmm0; the blob reads xmm0.
            from unicorn.x86_const import UC_X86_REG_XMM0
            uc.reg_write(UC_X86_REG_XMM0,
                         struct.unpack("<Q", struct.pack("<d", val))[0])
            return emu._ret(uc, struct.unpack(
                "<Q", struct.pack("<d", val))[0])
        # Plain integer/pointer forwarding: close, step, reset,
        # clear_bindings, finalize, busy_timeout, changes,
        # last_insert_rowid, bind_parameter_count, bind_null,
        # column_count, column_type, column_int64, column_bytes.
        fn = getattr(L, name)
        if name in ("sqlite3_busy_timeout", "sqlite3_bind_null",
                    "sqlite3_column_type", "sqlite3_column_int64",
                    "sqlite3_column_bytes"):
            rc = fn(ctypes.c_void_p(rcx), rdx & 0xffffffff)
        else:
            rc = fn(ctypes.c_void_p(rcx))
        return emu._ret(uc, rc & 0xffffffffffffffff)


class Emu(agent.Emu):
    """Base emulator + cooperative guest-thread scheduler (Blocco C).

    Guest threads are register contexts on one Unicorn instance,
    switched only at blocking WinAPI calls (WaitForSingleObject,
    SRW acquire, condition-variable sleep, Sleep, thread exit).
    That proves the thread blob's spawn/join/channel/cancel logic
    and its WinAPI surface; it does NOT prove true parallel
    execution, preemption (a busy worker that never blocks starves
    a join/recv timeout, where real Windows would fire it), or
    memory-model races. Virtual tick clock advances only when no
    guest thread is runnable, to the earliest blocked deadline.
    """

    def __init__(self, *a, **kw):
        super().__init__(*a, **kw)
        self.sqlite = None
        self.sqlite_stub_base = self.stub_base + 0x8000
        self.stub_names[self.stub_base + 0xFE00] = "__thread_exit"
        # Nonzero like a real GetTickCount64 after boot: the
        # thread blob uses deadline 0 as wait-forever sentinel.
        self.tick_ms = 100000
        self.current_tid = 1
        self.next_tid = 2
        self.threads = {1: {"tid": 1, "handle": None,
                            "state": "runnable", "regs": None,
                            "tls": {}, "exit_code": None,
                            "wait": None, "result": 0}}
        self.srw_owner = {}
        self.tls_next = 1
        self.thread_stack_next = 0x400000000

    # -- guest-thread scheduler ------------------------------------
    def _reg_ids(self):
        from unicorn import x86_const as x
        names = ["RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP",
                 "RSP", "R8", "R9", "R10", "R11", "R12", "R13",
                 "R14", "R15", "RIP", "RFLAGS"]
        ids = [getattr(x, f"UC_X86_REG_{n}") for n in names]
        ids += [getattr(x, f"UC_X86_REG_XMM{i}") for i in range(16)]
        return ids

    def _save_regs(self, uc, rip, rsp):
        regs = [uc.reg_read(r) for r in self._reg_ids()]
        regs[7] = rsp          # RSP
        regs[16] = rip         # RIP
        return regs

    def _restore_regs(self, uc, thread):
        regs = list(thread["regs"])
        regs[0] = thread["result"] & 0xFFFFFFFFFFFFFFFF  # RAX
        for reg, val in zip(self._reg_ids(), regs):
            uc.reg_write(reg, val)

    def _try_wake(self, t):
        """Result if blocked thread t can proceed now, else None.
        Reserving side effects (SRW acquire) happen here."""
        wait = t["wait"]
        if wait is None:
            return t["result"]
        kind = wait[0]
        if kind == "wait_single":
            target = self.threads.get(wait[1])
            if target is None or target["state"] == "done":
                return 0                       # WAIT_OBJECT_0
            if wait[2] is not None and self.tick_ms >= wait[2]:
                return 0x102                   # WAIT_TIMEOUT
            return None
        if kind == "srw":
            if self.srw_owner.get(wait[1]) is None:
                self.srw_owner[wait[1]] = t["tid"]
                return 0
            return None
        if kind == "cond":
            _, cond, srw, deadline, signaled = wait
            timed_out = deadline is not None and \
                self.tick_ms >= deadline
            if not signaled and not timed_out:
                return None
            if self.srw_owner.get(srw) is not None:
                return None        # woken, waiting to re-acquire
            self.srw_owner[srw] = t["tid"]
            return 1 if signaled else 0
        if kind == "sleep":
            if wait[1] is None:
                return None
            return 0 if self.tick_ms >= wait[1] else None
        return 0

    def _wake_blocked(self):
        for t in sorted(self.threads.values(),
                        key=lambda t: t["tid"]):
            if t["state"] != "blocked":
                continue
            result = self._try_wake(t)
            if result is not None:
                t["state"] = "runnable"
                t["wait"] = None
                t["result"] = result

    def _schedule(self, uc):
        """Switch to a runnable guest thread; advance the virtual
        clock when all are blocked. Deadlock is an error, not a
        hang."""
        while True:
            self._wake_blocked()
            runnable = [t for t in self.threads.values()
                        if t["state"] == "runnable"
                        and t["tid"] != self.current_tid]
            if runnable:
                nxt = min(runnable, key=lambda t: t["tid"])
                self.current_tid = nxt["tid"]
                self._restore_regs(uc, nxt)
                return
            deadlines = []
            for t in self.threads.values():
                if t["state"] != "blocked" or t["wait"] is None:
                    continue
                wait = t["wait"]
                if wait[0] == "wait_single" and wait[2] is not None:
                    deadlines.append(wait[2])
                elif wait[0] == "cond" and wait[3] is not None:
                    deadlines.append(wait[3])
                elif wait[0] == "sleep" and wait[1] is not None:
                    deadlines.append(wait[1])
            if not deadlines:
                raise RuntimeError(
                    "guest thread deadlock: no runnable thread, "
                    "no pending deadline")
            advance = max(0, min(deadlines) - self.tick_ms)
            self.tick_ms += advance
            self.now += advance * (self.FREQ // 1000)

    def _block(self, uc, wait):
        rsp = uc.reg_read(UC_X86_REG_RSP)
        ret = struct.unpack("<Q", uc.mem_read(rsp, 8))[0]
        cur = self.threads[self.current_tid]
        cur["regs"] = self._save_regs(uc, ret, rsp + 8)
        cur["state"] = "blocked"
        cur["wait"] = wait
        self._schedule(uc)

    def _thread_exit(self, uc, code):
        cur = self.threads[self.current_tid]
        cur["state"] = "done"
        cur["exit_code"] = code & 0xFFFFFFFF
        cur["wait"] = None
        if self.current_tid == 1:
            self.exit_code = code & 0xFFFFFFFF
            uc.emu_stop()
            return
        self._schedule(uc)

    def _release_srw(self, addr):
        if self.srw_owner.get(addr) == self.current_tid:
            del self.srw_owner[addr]
        self._wake_blocked()

    def _thread_hook(self, uc, nm, rcx, rdx, r8, r9, stack_arg):
        """Returns True when the call was handled here."""
        cur = self.threads[self.current_tid]
        if nm == "__thread_exit":
            self._thread_exit(uc, uc.reg_read(UC_X86_REG_RAX))
            return True
        if nm == "ExitThread":
            self._thread_exit(uc, rcx)
            return True
        if nm == "GetCurrentThreadId":
            self._ret(uc, self.current_tid)
            return True
        if nm == "GetCurrentThread":
            self._ret(uc, 0xFFFFFFFFFFFFFFFE)
            return True
        if nm == "GetTickCount64" or nm == "GetTickCount":
            self._ret(uc, self.tick_ms)
            return True
        if nm == "TlsAlloc":
            idx = self.tls_next
            self.tls_next += 1
            self._ret(uc, idx)
            return True
        if nm == "TlsFree":
            self._ret(uc, 1)
            return True
        if nm == "TlsGetValue":
            self._ret(uc, cur["tls"].get(rcx & 0xFFFFFFFF, 0))
            return True
        if nm == "TlsSetValue":
            cur["tls"][rcx & 0xFFFFFFFF] = rdx
            self._ret(uc, 1)
            return True
        if nm == "CreateThread":
            start, param = r8, r9
            tid = self.next_tid
            self.next_tid += 1
            handle = self.new_handle("thread", tid=tid)
            stack_size = 8 * 1024 * 1024
            stack_base = self.thread_stack_next
            self.thread_stack_next += stack_size
            uc.mem_map(stack_base, stack_size)
            rsp = stack_base + stack_size - 0x1000
            uc.mem_write(stack_base + stack_size - 0x10000,
                         b"\xaa" * 0x10000)   # dirty stack top
            uc.mem_write(rsp, struct.pack(
                "<Q", self.stub_base + 0xFE00))
            regs = [0] * len(self._reg_ids())
            regs[2] = param                    # RCX
            regs[7] = rsp                      # RSP
            regs[16] = start                   # RIP
            regs[17] = 0x202                   # RFLAGS (IF)
            self.threads[tid] = {"tid": tid, "handle": handle,
                                 "state": "runnable", "regs": regs,
                                 "tls": {}, "exit_code": None,
                                 "wait": None, "result": 0}
            tid_ptr = stack_arg(5)
            if tid_ptr:
                uc.mem_write(tid_ptr, struct.pack("<I", tid))
            self._ret(uc, handle)
            return True
        if nm == "WaitForSingleObject":
            ent = self.handles.get(rcx)
            if not ent or ent.get("kind") != "thread":
                self._ret(uc, 0)   # non-thread handle: signaled
                return True
            target = self.threads[ent["tid"]]
            timeout = rdx & 0xFFFFFFFF
            if target["state"] == "done":
                self._ret(uc, 0)
            elif timeout == 0:
                self._ret(uc, 0x102)
            else:
                deadline = None if timeout == 0xFFFFFFFF \
                    else self.tick_ms + timeout
                self._block(uc, ("wait_single", ent["tid"],
                                 deadline))
            return True
        if nm == "CloseHandle":
            ent = self.handles.get(rcx)
            if ent and ent.get("kind") == "thread":
                self._ret(uc, 1)   # thread record survives close
                return True
            return False
        if nm in ("InitializeSRWLock", "InitializeConditionVariable"):
            uc.mem_write(rcx, b"\0" * 8)
            self._ret(uc, 0)
            return True
        if nm == "AcquireSRWLockExclusive":
            if self.srw_owner.get(rcx) is None:
                self.srw_owner[rcx] = self.current_tid
                self._ret(uc, 0)
            else:
                self._block(uc, ("srw", rcx))
            return True
        if nm == "TryAcquireSRWLockExclusive":
            if self.srw_owner.get(rcx) is None:
                self.srw_owner[rcx] = self.current_tid
                self._ret(uc, 1)
            else:
                self._ret(uc, 0)
            return True
        if nm == "ReleaseSRWLockExclusive":
            self._release_srw(rcx)
            self._ret(uc, 0)
            return True
        if nm == "SleepConditionVariableSRW":
            cond, srw = rcx, rdx
            timeout = r8 & 0xFFFFFFFF
            deadline = None if timeout == 0xFFFFFFFF \
                else self.tick_ms + timeout
            self._release_srw(srw)
            self._block(uc, ("cond", cond, srw, deadline, False))
            return True
        if nm in ("WakeAllConditionVariable",
                  "WakeConditionVariable"):
            woken = 0
            for t in sorted(self.threads.values(),
                            key=lambda t: t["tid"]):
                if t["state"] == "blocked" and t["wait"] and \
                        t["wait"][0] == "cond" and \
                        t["wait"][1] == rcx and not t["wait"][4]:
                    t["wait"] = t["wait"][:4] + (True,)
                    woken += 1
                    if nm == "WakeConditionVariable":
                        break
            self._wake_blocked()
            self._ret(uc, 0)
            return True
        if nm == "Sleep":
            ms = rcx & 0xFFFFFFFF
            if ms == 0xFFFFFFFF:
                self._block(uc, ("sleep", None))
            elif ms and any(t["state"] == "runnable"
                            and t["tid"] != self.current_tid
                            for t in self.threads.values()):
                self._block(uc, ("sleep", self.tick_ms + ms))
            else:
                self.tick_ms += ms
                self.now += ms * (self.FREQ // 1000)
                self._ret(uc, 0)
            return True
        if nm == "SwitchToThread":
            if any(t["state"] == "runnable"
                   and t["tid"] != self.current_tid
                   for t in self.threads.values()):
                cur["result"] = 1
                self._block(uc, None)
                # _block with wait None wakes immediately in
                # _wake_blocked only after another thread ran:
                # state was blocked during _schedule, so the
                # other thread was picked first.
            else:
                self._ret(uc, 0)
            return True
        return False

    def _wstr(self, uc, addr):
        out = bytearray()
        while True:
            chunk = bytes(uc.mem_read(addr + len(out), 64))
            for i in range(0, len(chunk) - 1, 2):
                if chunk[i:i + 2] == b"\0\0":
                    out += chunk[:i]
                    return bytes(out).decode("utf-16-le")
            out += chunk

    def _hook(self, uc, address, size, user):
        nm = self.stub_names.get(address)
        if nm is None:
            return
        rcx = uc.reg_read(UC_X86_REG_RCX)
        rdx = uc.reg_read(UC_X86_REG_RDX)
        r8 = uc.reg_read(UC_X86_REG_R8)
        r9 = uc.reg_read(UC_X86_REG_R9)
        rsp = uc.reg_read(UC_X86_REG_RSP)

        def stack_arg(i):
            return struct.unpack(
                "<Q", uc.mem_read(rsp + 0x28 + (i - 4) * 8, 8))[0]

        if self._thread_hook(uc, nm, rcx, rdx, r8, r9, stack_arg):
            return
        if nm == "MultiByteToWideChar":
            cch = r9 & 0xffffffff
            raw = (self._cstr(uc, r8) if cch == 0xffffffff
                   else bytes(uc.mem_read(r8, cch)))
            try:
                text = raw.decode("utf-8")  # strict: overlong/surrogate
            except UnicodeDecodeError:
                self.last_error = 1113
                return self._ret(uc, 0)
            units = text.encode("utf-16-le")
            need = len(units) // 2 + (1 if cch == 0xffffffff else 0)
            dst, cap = stack_arg(4), stack_arg(5) & 0xffffffff
            if dst == 0:
                return self._ret(uc, need)
            if cap < need:
                self.last_error = 122
                return self._ret(uc, 0)
            uc.mem_write(dst, units + (b"\0\0" if cch == 0xffffffff
                                       else b""))
            return self._ret(uc, need)
        if nm in ("CreateFileW", "DeleteFileW", "MoveFileExW"):
            if nm == "CreateFileW":
                path = agent.norm(self._wstr(uc, rcx))
                access = rdx & 0xffffffff
                disposition = stack_arg(4) & 0xffffffff
                parent = path.rsplit("/", 1)[0] if "/" in path else ""
                exists = path in self.files
                if disposition == 3 and not exists:
                    self.last_error = 2
                    return self._ret(uc, 0xffffffffffffffff)
                if disposition == 1 and exists:
                    self.last_error = 80
                    return self._ret(uc, 0xffffffffffffffff)
                if parent not in self.dirs and parent != "":
                    self.last_error = 3
                    return self._ret(uc, 0xffffffffffffffff)
                if disposition == 2:
                    self.files[path] = bytearray()
                elif path not in self.files:
                    self.files[path] = bytearray()
                append = bool(access & 0x0004) and not (access & 0x40000000)
                h = self.new_handle("file", path=path, pos=0,
                                    append=append)
                return self._ret(uc, h)
            if nm == "DeleteFileW":
                path = agent.norm(self._wstr(uc, rcx))
                if path in self.files:
                    del self.files[path]
                    return self._ret(uc, 1)
                self.last_error = 2
                return self._ret(uc, 0)
            src = agent.norm(self._wstr(uc, rcx))
            dst = agent.norm(self._wstr(uc, rdx))
            if src not in self.files:
                self.last_error = 2
                return self._ret(uc, 0)
            if dst in self.files and not (r8 & 0x1):
                self.last_error = 183
                return self._ret(uc, 0)
            self.files[dst] = self.files.pop(src)
            return self._ret(uc, 1)
        if nm == "GetFileAttributesExA":
            # Base stub zeroes mtime; a real file has mtime > 0.
            rc = super()._hook(uc, address, size, user)
            # _ret already moved RIP; patch the FILETIME fields
            # (creation/access/write at +4/+12/+20) in the buffer.
            for off in (4, 12, 20):
                uc.mem_write(r8 + off,
                             struct.pack("<Q", 133500000000000000))
            return rc
        if nm == "GetSystemDirectoryA":
            raw = b"C:\\Windows\\System32"
            if (rdx & 0xffffffff) <= len(raw):
                return self._ret(uc, len(raw) + 1)
            uc.mem_write(rcx, raw + b"\0")
            return self._ret(uc, len(raw))
        if nm == "LoadLibraryExA":
            path = self._cstr(uc, rcx).decode("latin1")
            flags = r8 & 0xffffffff
            if (os.environ.get("NOD3_EMU_NO_SQLITE")
                    or not path.lower().endswith("\\winsqlite3.dll")
                    or not (flags & 0x800)):
                self.last_error = 126
                return self._ret(uc, 0)
            if self.sqlite is None:
                self.sqlite = SqliteDouble(self)
            return self._ret(uc, 0x5100)
        if nm == "GetProcAddress":
            name = self._cstr(uc, rdx).decode("latin1")
            if rcx != 0x5100 or name not in SQLITE_SYMBOLS:
                return self._ret(uc, 0)
            addr = (self.sqlite_stub_base
                    + SQLITE_SYMBOLS.index(name) * 16)
            self.stub_names[addr] = name
            return self._ret(uc, addr)
        if nm in SQLITE_SYMBOLS:
            return self.sqlite.call(uc, nm, rcx, rdx, r8, r9, stack_arg)
        return super()._hook(uc, address, size, user)


DEFAULT_CASES = [
    "unicode_filename", "std_sqlite_pack", "std_ml_pack",
    "unicode_file_ops", "sqlite_errors", "ml_ops_errors",
    "thread_pack", "thread_channel", "thread_copy_cancel",
    "thread_worker_error", "thread_pack_coexistence",
]


def aligned_sse_violations(exe):
    """CI47 regression guard: Unicorn does not enforce movdqa/
    movaps memory alignment, real Windows faults 0xC0000005.
    Scan .text for RIP-relative aligned SSE loads/stores
    (66 0f 6f / 66 0f 7f movdqa, 0f 28 / 0f 29 movaps, modrm
    mod=00 r/m=101) and require the target RVA 16-aligned.
    Byte-pattern scan: a false positive inside other bytes or
    constants fails loudly here rather than passing silently;
    none exists in the current corpus."""
    import struct as _st
    data = exe.read_bytes()
    pe = _st.unpack_from("<I", data, 0x3c)[0]
    nsec = _st.unpack_from("<H", data, pe + 6)[0]
    opt = pe + 24
    sec = opt + _st.unpack_from("<H", data, pe + 20)[0]
    bad = []
    for i in range(nsec):
        o = sec + i * 40
        name = data[o:o + 8].rstrip(b"\0")
        vsize, vaddr, rsize, rptr = _st.unpack_from("<IIII", data, o + 8)
        if name != b".text":
            continue
        text = data[rptr:rptr + rsize]
        for j in range(len(text) - 8):
            b = text[j:j + 4]
            if b[:3] in (b"\x66\x0f\x6f", b"\x66\x0f\x7f") \
                    and b[3] & 0xc7 == 0x05:
                disp = _st.unpack_from("<i", text, j + 4)[0]
                target = vaddr + j + 8 + disp
                if target % 16:
                    bad.append((hex(vaddr + j), hex(target)))
            elif b[:2] in (b"\x0f\x28", b"\x0f\x29") \
                    and b[2] & 0xc7 == 0x05:
                disp = _st.unpack_from("<i", text, j + 3)[0]
                target = vaddr + j + 7 + disp
                if target % 16:
                    bad.append((hex(vaddr + j), hex(target)))
    return bad

def main(argv):
    manifest = json.loads(
        (ROOT / "tests/parity/manifest.json").read_text())
    cases = {c["id"]: c for c in manifest["cases"]}
    ids = argv or DEFAULT_CASES
    parity.TIMEOUT = 600  # slow shared CPU: nod3c rebuild
    parity.ensure_nod3c()
    failures = 0
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        unified = (Path(os.environ["NOD3_UNIFIED_EMU"])
                   if os.environ.get("NOD3_UNIFIED_EMU")
                   else agent.build_unified(tmp))
        for cid in ids:
            case = cases[cid]
            source = ROOT / case["file"]
            work = tmp / cid
            work.mkdir()
            # Native side under the emulator.
            exe = work / "program.exe"
            emit = subprocess.run(
                [str(unified), "--ir79-native-auto-gc-aslr-unwind",
                 str(source), str(exe)],
                capture_output=True, text=True,
                env={**os.environ, "NOD3_HOME": str(ROOT)})
            if emit.returncode != 0 or not exe.exists():
                print(f"FAIL {cid}: emit rc={emit.returncode} "
                      f"{emit.stderr.strip()}")
                failures += 1
                continue
            violations = aligned_sse_violations(exe)
            if violations:
                print(f"FAIL {cid}: unaligned movdqa/movaps target(s) "
                      f"{violations} (CI47: faults on real Windows, "
                      f"emulator would pass)")
                failures += 1
                continue
            fixtures = {k: v.encode()
                        for k, v in (case.get("fixtures") or {}).items()}
            dirs = sorted({str(Path(k).parent) for k in fixtures
                           if str(Path(k).parent) != "."})
            emu = Emu(exe, fixtures, dirs, case.get("env") or {},
                      case.get("args") or [],
                      (case.get("stdin") or "").encode(), str(work))
            try:
                code = emu.run()
            except Exception as exc:  # emulator fault = crash evidence
                print(f"FAIL {cid}: emulator fault {exc} "
                      f"stdout_so_far={bytes(emu.stdout)!r}")
                failures += 1
                continue
            emu_out = parity.normalize(
                bytes(emu.stdout).decode("utf-8", "replace"))
            emu_files = {k: bytes(v).decode("utf-8", "replace")
                         for k, v in emu.files.items()}
            ok = (emu_out == case["expected_stdout"]
                  and code == case.get("expected_exit", 0)
                  and all(emu_files.get(k) == v for k, v in
                          (case.get("expected_files") or {}).items()))
            detail = ""
            if not os.environ.get("NOD3_EMU_NO_SQLITE"):
                (work / "gen" / "run").mkdir(parents=True)
                gen = parity.run_general(case, source, work / "gen")
                same = (gen["stdout"] == emu_out
                        and gen["exit"] == code
                        and all(gen["files"].get(k) == emu_files.get(k)
                                for k in case.get("expected_files") or {}))
                ok = ok and gen["status"] == "PASS" and same
                detail = (f" general={gen['status']} "
                          f"out={gen['stdout']!r} exit={gen['exit']}")
            print(f"{'PASS' if ok else 'FAIL'} {cid}: "
                  f"emu out={emu_out!r} exit={code} "
                  f"files={ {k: emu_files.get(k) for k in case.get('expected_files') or {}} }"
                  f"{detail}")
            failures += 0 if ok else 1
    print(f"pe64_emu_parity: {len(ids) - failures}/{len(ids)} PASS")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
