#!/usr/bin/env python3
"""SUPERARE2 blocco 4: PE64 IR79 agent runtime vs General.

Builds the unified compiler on Linux via bench/superare/pe64_stub,
emits IR79 executables for agent programs, runs them under Unicorn
(dirty 0xAA stack, virtual filesystem/env/clock, WinAPI stubs), and
asserts byte-identical stdout, exit code, audit JSON and
stderr (blocco C: PE64 agent trace frames carry (file:line)
and the frames-total line exactly like General; see compare()),
and
final files against the General backend running the same program
with the same seed files, env, args and stdin.

This is emulator evidence only: it does not prove execution on real
Windows (declared in docs/agent.md and docs/TARGETS.md).

Run: PYTHONNOUSERSITE=0 python3 tests/superare2_pe64_agent_integration.py
(Unicorn lives in the user site-packages in this workspace.)
"""
import os, re, socket, struct, subprocess, sys, tempfile, threading
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path.home() / ".local/lib/python3.12/site-packages"))
from unicorn import Uc, UC_ARCH_X86, UC_MODE_64, UC_HOOK_CODE
from unicorn.x86_const import (UC_X86_REG_RSP, UC_X86_REG_RAX,
    UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_R9,
    UC_X86_REG_RIP)

PASS = 0

def ok(cond, label, extra=""):
    global PASS
    assert cond, f"{label}: {extra}"
    PASS += 1
    print(f"PASS {label}")

def parse_pe(data):
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    assert data[pe:pe+4] == b"PE\0\0"
    nsec = struct.unpack_from("<H", data, pe+6)[0]
    opt = pe + 24
    entry = struct.unpack_from("<I", data, opt+16)[0]
    base = struct.unpack_from("<Q", data, opt+24)[0]
    size_image = struct.unpack_from("<I", data, opt+56)[0]
    imp_rva = struct.unpack_from("<I", data, opt+120)[0]
    secs = []
    for i in range(nsec):
        off = opt + 240 + i*40
        vsize, vaddr, rawsize, rawoff = struct.unpack_from(
            "<IIII", data, off+8)
        secs.append((vaddr, vsize, rawoff, rawsize))
    def rva2off(rva):
        for vaddr, vsize, rawoff, rawsize in secs:
            if vaddr <= rva < vaddr + max(vsize, rawsize):
                return rawoff + (rva - vaddr)
        raise ValueError(hex(rva))
    imports = []
    if imp_rva:
        d = rva2off(imp_rva)
        while True:
            oft, _, _, name_rva, ft = struct.unpack_from(
                "<IIIII", data, d)
            if oft == 0 and ft == 0:
                break
            thunk = oft or ft
            i = 0
            while True:
                val = struct.unpack_from(
                    "<Q", data, rva2off(thunk + i*8))[0]
                if val == 0:
                    break
                nm = data[rva2off(val & 0x7fffffff)+2:].split(
                    b"\0")[0].decode()
                imports.append((nm, ft + i*8))
                i += 1
            d += 20
    return base, entry, size_image, secs, imports

def norm(path):
    path = path.replace("\\", "/")
    parts = []
    for part in path.split("/"):
        if part in ("", "."):
            continue
        if part == "..":
            if parts:
                parts.pop()
            else:
                parts.append(part)
        else:
            parts.append(part)
    return "/".join(parts)

class Emu:
    """IR79 PE under Unicorn: dirty stack, virtual FS/env/clock."""
    FREQ = 10_000_000
    def __init__(self, exe, files, dirs, env, args, stdin, cwd,
                 qpc_step=0):
        self.data = Path(exe).read_bytes()
        (self.base, self.entry, self.size_image,
         self.secs, self.imports) = parse_pe(self.data)
        self.files = {norm(k): bytearray(v) for k, v in files.items()}
        self.dirs = {norm(d) for d in dirs} | {""}
        self.env = dict(env)
        self.args = args
        self.stdin = bytearray(stdin)
        self.cwd = cwd
        self.qpc_step = qpc_step
        self.now = 1_000_000_000  # virtual QPC ticks
        self.stdout = bytearray(); self.stderr = bytearray()
        self.exit_code = None
        self.heap_ptr = 0x200000000
        self.stub_base = 0x300000000
        self.stub_names = {}
        self.handles = {}
        self.next_handle = 0x2000
        self.last_error = 0
        self.find_state = {}
        self.sock_next = 0x7000
        self.recv_queue = bytearray(b"PONG\n")
        self.sent = bytearray()

    def new_handle(self, kind, **kw):
        h = self.next_handle; self.next_handle += 0x10
        self.handles[h] = dict(kind=kind, **kw)
        return h

    def run(self, max_insn=2_000_000_000):
        uc = Uc(UC_ARCH_X86, UC_MODE_64)
        self.uc = uc
        img = (self.size_image + 0xfff) & ~0xfff
        uc.mem_map(self.base, img)
        uc.mem_write(self.base, self.data[:0x400])
        for vaddr, vsize, rawoff, rawsize in self.secs:
            if rawsize:
                uc.mem_write(self.base+vaddr,
                             self.data[rawoff:rawoff+rawsize])
        stack_base, stack_size = 0x100000000, 16*1024*1024
        uc.mem_map(stack_base, stack_size)
        uc.mem_write(stack_base, b"\xaa" * stack_size)  # dirty stack
        uc.mem_map(self.heap_ptr, 256*1024*1024)
        uc.mem_map(self.stub_base, 0x10000)
        uc.mem_write(self.stub_base, b"\xc3" * 0x10000)
        cmdline = self.stub_base + 0xf000
        text = "program" + "".join(
            " " + a for a in self.args)
        uc.mem_write(cmdline, text.encode() + b"\0")
        self.cmdline = cmdline
        for i, (nm, iat_rva) in enumerate(self.imports):
            addr = self.stub_base + i*16
            self.stub_names[addr] = nm
            uc.mem_write(self.base+iat_rva, struct.pack("<Q", addr))
        rsp = stack_base + stack_size - 0x1000
        uc.mem_write(rsp, struct.pack("<Q", self.stub_base + 0xff00))
        self.stub_names[self.stub_base+0xff00] = "__sentinel"
        uc.reg_write(UC_X86_REG_RSP, rsp)
        uc.hook_add(UC_HOOK_CODE, self._hook)
        try:
            uc.emu_start(self.base+self.entry, 0, count=max_insn)
        except Exception as e:
            if self.exit_code is None:
                raise RuntimeError(
                    f"emu fault rip={uc.reg_read(UC_X86_REG_RIP):#x}: {e}")
        return self.exit_code

    def _ret(self, uc, value):
        rsp = uc.reg_read(UC_X86_REG_RSP)
        ret = struct.unpack("<Q", uc.mem_read(rsp, 8))[0]
        uc.reg_write(UC_X86_REG_RSP, rsp+8)
        uc.reg_write(UC_X86_REG_RAX, value & 0xffffffffffffffff)
        uc.reg_write(UC_X86_REG_RIP, ret)

    def _cstr(self, uc, addr):
        out = bytearray()
        while True:
            chunk = bytes(uc.mem_read(addr+len(out), 64))
            end = chunk.find(b"\0")
            if end >= 0:
                out += chunk[:end]
                return bytes(out)
            out += chunk

    def _wstr(self, uc, addr):
        out = bytearray()
        while True:
            chunk = bytes(uc.mem_read(addr+len(out), 64))
            for i in range(0, len(chunk)-1, 2):
                if chunk[i:i+2] == b"\0\0":
                    out += chunk[:i]
                    return bytes(out).decode("utf-16-le")
            out += chunk

    def _hook(self, uc, address, size, user):
        nm = self.stub_names.get(address)
        if nm is None:
            return
        rcx = uc.reg_read(UC_X86_REG_RCX); rdx = uc.reg_read(UC_X86_REG_RDX)
        r8 = uc.reg_read(UC_X86_REG_R8); r9 = uc.reg_read(UC_X86_REG_R9)
        rsp = uc.reg_read(UC_X86_REG_RSP)
        def stack_arg(i):
            return struct.unpack(
                "<Q", uc.mem_read(rsp+0x28+(i-4)*8, 8))[0]
        # Fronte C: IR79 file paths are WinAPI-W; decode wide paths
        # and reuse the A handlers below.
        wpath = wpath2 = None
        if nm in ("CreateFileW", "DeleteFileW", "MoveFileExW"):
            wpath = norm(self._wstr(uc, rcx))
            if nm == "MoveFileExW":
                wpath2 = norm(self._wstr(uc, rdx))
            nm = nm[:-1] + "A"
        if nm == "MultiByteToWideChar":
            cch = r9 & 0xffffffff
            raw = (self._cstr(uc, r8) if cch == 0xffffffff
                   else bytes(uc.mem_read(r8, cch)))
            try:
                text = raw.decode("utf-8")
            except UnicodeDecodeError:
                self.last_error = 1113
                return self._ret(uc, 0)
            units = text.encode("utf-16-le")
            need = len(units)//2 + (1 if cch == 0xffffffff else 0)
            dst, cap = stack_arg(4), stack_arg(5) & 0xffffffff
            if dst == 0:
                return self._ret(uc, need)
            if cap < need:
                self.last_error = 122
                return self._ret(uc, 0)
            uc.mem_write(dst, units +
                         (b"\0\0" if cch == 0xffffffff else b""))
            return self._ret(uc, need)
        if nm == "__sentinel" or nm == "ExitProcess":
            self.exit_code = (rcx & 0xffffffff
                              if nm == "ExitProcess" else 0)
            uc.emu_stop(); return
        if nm == "GetStdHandle":
            kind = (rcx & 0xffffffff)
            h = 0x1001 if kind == 0xfffffff5 else 0x1002
            if kind == 0xfffffff6:
                h = 0x1003
            return self._ret(uc, h)
        if nm == "WriteFile":
            buf = bytes(uc.mem_read(rdx, r8))
            if rcx == 0x1001:
                self.stdout.extend(buf)
            elif rcx == 0x1002:
                self.stderr.extend(buf)
            else:
                ent = self.handles.get(rcx)
                if ent and ent["kind"] == "file":
                    data = self.files.setdefault(ent["path"], bytearray())
                    if ent["append"]:
                        data.extend(buf)
                    else:
                        pos = ent["pos"]
                        data[pos:pos+len(buf)] = buf
                        ent["pos"] = pos + len(buf)
            if r9:
                uc.mem_write(r9, struct.pack("<I", r8))
            return self._ret(uc, 1)
        if nm == "ReadFile":
            if rcx == 0x1003:
                data = bytes(self.stdin[:r8])
                del self.stdin[:len(data)]
            else:
                ent = self.handles.get(rcx)
                if not ent or ent["kind"] != "file":
                    self.last_error = 6
                    return self._ret(uc, 0)
                content = self.files.get(ent["path"], bytearray())
                data = bytes(content[ent["pos"]:ent["pos"]+r8])
                ent["pos"] += len(data)
            if data:
                uc.mem_write(rdx, data)
            if r9:
                uc.mem_write(r9, struct.pack("<I", len(data)))
            return self._ret(uc, 1)
        if nm == "CreateFileA":
            path = wpath if wpath is not None else \
                norm(self._cstr(uc, rcx).decode("latin1"))
            access = rdx & 0xffffffff
            disposition = stack_arg(4) & 0xffffffff
            parent = path.rsplit("/", 1)[0] if "/" in path else ""
            exists = path in self.files
            if disposition == 3 and not exists:      # OPEN_EXISTING
                self.last_error = 2
                return self._ret(uc, 0xffffffffffffffff)
            if disposition == 1 and exists:          # CREATE_NEW
                self.last_error = 80
                return self._ret(uc, 0xffffffffffffffff)
            if parent not in self.dirs and parent != "":
                self.last_error = 3
                return self._ret(uc, 0xffffffffffffffff)
            if disposition == 2:                     # CREATE_ALWAYS
                self.files[path] = bytearray()
            elif path not in self.files:
                self.files[path] = bytearray()
            append = bool(access & 0x0004) and not (access & 0x40000000)
            h = self.new_handle("file", path=path, pos=0,
                                append=append)
            return self._ret(uc, h)
        if nm == "CloseHandle" or nm == "FindClose":
            self.handles.pop(rcx, None)
            self.find_state.pop(rcx, None)
            return self._ret(uc, 1)
        if nm == "GetFileSize":
            ent = self.handles.get(rcx)
            if not ent:
                self.last_error = 6
                return self._ret(uc, 0xffffffff)
            size = len(self.files.get(ent["path"], b""))
            if rdx:
                uc.mem_write(rdx, struct.pack("<I", size >> 32))
            return self._ret(uc, size & 0xffffffff)
        if nm == "DeleteFileA":
            path = wpath if wpath is not None else \
                norm(self._cstr(uc, rcx).decode("latin1"))
            if path in self.files:
                del self.files[path]
                return self._ret(uc, 1)
            self.last_error = 2
            return self._ret(uc, 0)
        if nm == "MoveFileExA":
            src = wpath if wpath is not None else \
                norm(self._cstr(uc, rcx).decode("latin1"))
            dst = wpath2 if wpath2 is not None else \
                norm(self._cstr(uc, rdx).decode("latin1"))
            if src not in self.files:
                self.last_error = 2
                return self._ret(uc, 0)
            if dst in self.files and not (r8 & 0x1):
                self.last_error = 183
                return self._ret(uc, 0)
            self.files[dst] = self.files.pop(src)
            return self._ret(uc, 1)
        if nm == "CreateDirectoryA":
            path = norm(self._cstr(uc, rcx).decode("latin1"))
            if path in self.dirs or path in self.files:
                self.last_error = 183
                return self._ret(uc, 0)
            parent = path.rsplit("/", 1)[0] if "/" in path else ""
            if parent not in self.dirs:
                self.last_error = 3
                return self._ret(uc, 0)
            self.dirs.add(path)
            return self._ret(uc, 1)
        if nm == "RemoveDirectoryA":
            path = norm(self._cstr(uc, rcx).decode("latin1"))
            if path not in self.dirs or path == "":
                self.last_error = 2
                return self._ret(uc, 0)
            prefix = path + "/"
            if any(p.startswith(prefix) for p in self.files) or \
               any(d.startswith(prefix) for d in self.dirs):
                self.last_error = 145
                return self._ret(uc, 0)
            self.dirs.discard(path)
            return self._ret(uc, 1)
        if nm in ("FindFirstFileA", "FindNextFileA"):
            if nm == "FindFirstFileA":
                pattern = norm(self._cstr(uc, rcx).decode("latin1"))
                # pattern ends with /* after norm keeps '*'
                base = pattern[:-2] if pattern.endswith("/*") else ""
                names = sorted(
                    p[len(base)+1:] if base else p
                    for p in list(self.files) + list(self.dirs)
                    if p and (not base or p.startswith(base + "/"))
                    and "/" not in (p[len(base)+1:] if base else p))
                if not names:
                    self.last_error = 18
                    return self._ret(uc, 0xffffffffffffffff)
                h = self.new_handle("find")
                self.find_state[h] = names
                name = names.pop(0)
                self._find_data(uc, rdx, name)
                return self._ret(uc, h)
            names = self.find_state.get(rcx)
            if not names:
                self.last_error = 18
                return self._ret(uc, 0)
            self._find_data(uc, rdx, names.pop(0))
            return self._ret(uc, 1)
        if nm == "GetFileAttributesExA":
            path = norm(self._cstr(uc, rcx).decode("latin1"))
            if path in self.dirs:
                attrs, size = 0x10, 0
            elif path in self.files:
                attrs, size = 0x80, len(self.files[path])
            else:
                self.last_error = 2
                return self._ret(uc, 0)
            uc.mem_write(r8, b"\0" * 36)
            uc.mem_write(r8, struct.pack("<I", attrs))
            uc.mem_write(r8+28, struct.pack("<I", size >> 32))
            uc.mem_write(r8+32, struct.pack("<I", size & 0xffffffff))
            return self._ret(uc, 1)
        if nm == "GetEnvironmentVariableA":
            name = self._cstr(uc, rcx).decode("latin1")
            value = self.env.get(name)
            if value is None:
                self.last_error = 203
                return self._ret(uc, 0)
            raw = value.encode()
            if len(raw) + 1 > r8:
                return self._ret(uc, len(raw) + 1)
            uc.mem_write(rdx, raw + b"\0")
            return self._ret(uc, len(raw))
        if nm == "SetEnvironmentVariableA":
            name = self._cstr(uc, rcx).decode("latin1")
            if rdx:
                self.env[name] = self._cstr(uc, rdx).decode("latin1")
            else:
                self.env.pop(name, None)
            return self._ret(uc, 1)
        if nm == "GetCurrentDirectoryA":
            raw = self.cwd.encode()
            if len(raw) + 1 > rcx:
                return self._ret(uc, len(raw) + 1)
            uc.mem_write(rdx, raw + b"\0")
            return self._ret(uc, len(raw))
        if nm == "GetCommandLineA":
            return self._ret(uc, self.cmdline)
        if nm == "GetLastError":
            return self._ret(uc, self.last_error)
        if nm == "SetLastError":
            self.last_error = rcx & 0xffffffff
            return self._ret(uc, 0)
        if nm == "GetCurrentProcessId":
            return self._ret(uc, 4242)
        if nm == "QueryPerformanceFrequency":
            uc.mem_write(rcx, struct.pack("<Q", self.FREQ))
            return self._ret(uc, 1)
        if nm == "QueryPerformanceCounter":
            self.now += self.qpc_step
            uc.mem_write(rcx, struct.pack("<Q", self.now))
            return self._ret(uc, 1)
        if nm == "GetSystemTimeAsFileTime":
            ticks = 133500000000000000 + self.now // 100
            uc.mem_write(rcx, struct.pack("<Q", ticks))
            return self._ret(uc, 0)
        if nm == "Sleep":
            self.now += (rcx & 0xffffffff) * (self.FREQ // 1000)
            return self._ret(uc, 0)
        if nm == "FlushFileBuffers":
            return self._ret(uc, 1)
        if nm == "GetProcessHeap":
            return self._ret(uc, 0x5000)
        if nm == "HeapAlloc":
            size = (r8 + 15) & ~15
            ptr = self.heap_ptr; self.heap_ptr += size
            uc.mem_write(ptr, b"\xaa" * size)  # dirty heap
            if rdx & 0x8:
                uc.mem_write(ptr, b"\0" * size)
            return self._ret(uc, ptr)
        if nm == "HeapFree":
            return self._ret(uc, 1)
        if nm == "VirtualAlloc":
            size = (rdx + 0xfff) & ~0xfff
            ptr = self.heap_ptr; self.heap_ptr += size
            uc.mem_write(ptr, b"\0" * size)
            return self._ret(uc, ptr)
        # Winsock success surface for the allowed-host case.
        if nm == "WSAStartup":
            return self._ret(uc, 0)
        if nm == "getaddrinfo":
            ai = self.heap_ptr; self.heap_ptr += 0x100
            sockaddr = ai + 0x80
            uc.mem_write(ai, b"\0" * 0x100)
            uc.mem_write(ai+4, struct.pack("<III", 2, 1, 6))
            uc.mem_write(ai+16, struct.pack("<Q", 16))
            uc.mem_write(ai+32, struct.pack("<Q", sockaddr))
            uc.mem_write(r9, struct.pack("<Q", ai))
            return self._ret(uc, 0)
        if nm == "socket":
            self.sock_next += 0x10
            return self._ret(uc, self.sock_next)
        if nm in ("ioctlsocket", "connect", "setsockopt", "bind",
                  "listen", "freeaddrinfo", "closesocket", "WSACleanup"):
            return self._ret(uc, 0)
        if nm == "getsockopt":
            uc.mem_write(r9, struct.pack("<I", 0))
            return self._ret(uc, 0)
        if nm == "getsockname":
            uc.mem_write(rdx, struct.pack("<HH", 2, 0) + b"\0" * 12)
            return self._ret(uc, 0)
        if nm == "send":
            self.sent.extend(bytes(uc.mem_read(rdx, r8)))
            return self._ret(uc, r8)
        if nm == "recv":
            data = bytes(self.recv_queue[:r8])
            del self.recv_queue[:len(data)]
            if data:
                uc.mem_write(rdx, data)
            return self._ret(uc, len(data))
        if nm == "WSAGetLastError":
            return self._ret(uc, 0)
        if nm == "select":
            return self._ret(uc, 1)
        raise RuntimeError(f"unstubbed import {nm}")

    def _find_data(self, uc, addr, name):
        uc.mem_write(addr, b"\0" * 320)
        uc.mem_write(addr+44, name.encode() + b"\0")

class Fixture:
    """Echo server for the General side of the allowed TCP case."""
    def __init__(self):
        self.sock = socket.socket()
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(1)
        self.port = self.sock.getsockname()[1]
        self.thread = threading.Thread(target=self._serve, daemon=True)
    def _serve(self):
        try:
            conn, _ = self.sock.accept()
            data = conn.recv(4096)
            if data:
                conn.sendall(b"PONG\n")
            conn.close()
        except OSError:
            pass
    def start(self):
        self.thread.start()
        return self

def build_unified(tmp):
    exe = tmp / "nod3c_unified"
    subprocess.run(
        ["gcc", "-O1", "-std=gnu11", "-w",
         f"-I{ROOT}/bench/superare/pe64_stub", f"-I{ROOT}/include",
         f"-I{ROOT}/src", str(ROOT / "src/nod3c_unified_entry.c"),
         str(ROOT / "src/nod3_typed_ir.c"), "-o", str(exe), "-lm"],
        check=True, capture_output=True, text=True)
    return exe

def compare(unified, tmp, label, src, files=None, dirs=None, env=None,
            args=None, stdin=b"", qpc_step=0, audit=True,
            stderr_identical=True, stderr_time_line=False):
    files = files or {}; dirs = dirs or []; env = env or {}
    args = args or []
    case = tmp / label
    work = case / "work"; work.mkdir(parents=True)
    for d in dirs:
        (work / d).mkdir(parents=True, exist_ok=True)
    for name, content in files.items():
        p = work / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(content)
    prog = case / "prog.n3"
    prog.write_text(src)
    # General side
    gen_env = dict(os.environ, NOD3_HOME=str(ROOT), **env)
    if audit:
        gen_env["NOD3_AUDIT_FILE"] = str(work / "audit.log")
    build = subprocess.run(
        [sys.executable, str(ROOT / "tools/nod3.py"), "build",
         str(prog)], capture_output=True, text=True, timeout=120)
    assert build.returncode == 0, f"{label} general build: {build.stderr}"
    binary = ROOT / "build_general" / "prog"
    gen = subprocess.run(
        [str(binary), *args],
        cwd=work, env=gen_env, input=stdin, capture_output=True,
        timeout=120)
    gen_files = {}
    for p in sorted(work.rglob("*")):
        if p.is_file():
            gen_files[str(p.relative_to(work))] = p.read_bytes()
    # PE side
    exe = case / "prog.exe"
    emit = subprocess.run(
        [str(unified), "--ir79-native-auto-gc-aslr-unwind",
         str(prog), str(exe)], capture_output=True, text=True)
    ok(emit.returncode == 0 and exe.exists(), f"{label}_emit",
       emit.stderr)
    emu_env = dict(env)
    if audit:
        emu_env["NOD3_AUDIT_FILE"] = "audit.log"
    emu = Emu(exe, files, dirs, emu_env, args, stdin, str(work),
              qpc_step=qpc_step)
    code = emu.run()
    emu_files = {k: bytes(v) for k, v in emu.files.items()}
    detail = (f"\n general: exit={gen.returncode} out={gen.stdout!r} "
              f"err={gen.stderr!r} files={gen_files}\n"
              f" pe-emu:  exit={code} out={bytes(emu.stdout)!r} "
              f"err={bytes(emu.stderr)!r} files={emu_files}")
    ok(gen.returncode == code, f"{label}_exit", detail)
    ok(gen.stdout == bytes(emu.stdout), f"{label}_stdout", detail)
    if stderr_identical:
        # Blocco C: PE64 agent trace carries (file:line) per
        # frame and the frames-total line, byte-identical to
        # General. No normalization: a position regression on
        # either side fails here. Sole exception, declared:
        # time-budget cases cross the deadline at a wall-clock
        # instant on General and a QPC step in the emulator, so
        # the loop line at crossing is not a parity property;
        # those compare with line numbers (only) normalized,
        # file and frame names still exact.
        gen_err, emu_err = gen.stderr, bytes(emu.stderr)
        if stderr_time_line:
            gen_err = re.sub(rb":\d+\)", b":N)", gen_err)
            emu_err = re.sub(rb":\d+\)", b":N)", emu_err)
        ok(gen_err == emu_err, f"{label}_stderr", detail)
    else:
        # Declared residual: non-budget PE runtime errors are a
        # silent exit 2 (existing divergence); budget errors and
        # audit/stdout/exit stay identical.
        ok(bytes(emu.stderr) == b"" and gen.stderr != b"",
           f"{label}_stderr_declared", detail)
    ok(gen_files == emu_files, f"{label}_files_audit", detail)
    return gen, emu

AGENT = "intent agent, {clauses};\ncapabilities {caps};\n"

def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        unified = build_unified(tmp)

        # Seed virtual clock + monotonic ops-derived, exact.
        compare(unified, tmp, "seed_clock",
            AGENT.format(clauses="seed 42, ops 100000", caps="") +
            "fn main() -> int {\n"
            "  print(now_epoch());\n"
            "  print(monotonic());\n"
            "  print(monotonic());\n"
            "  return 0;\n}\n")

        # Ops budget: loop crosses, identical error + trace.
        compare(unified, tmp, "ops_budget",
            AGENT.format(clauses="ops 5000", caps="") +
            "fn spin() -> int {\n"
            "  var i: int = 0;\n"
            "  while (i < 1000000) { i = i + 1; }\n"
            "  return i;\n}\n"
            "fn main() -> int { print(spin()); return 0; }\n")

        # Output budget: first print fits, second refused whole.
        compare(unified, tmp, "output_budget",
            AGENT.format(clauses="output_bytes 10", caps="") +
            "fn main() -> int {\n"
            "  print(\"12345678\");\n"
            "  print(\"overflow\");\n"
            "  return 0;\n}\n")

        # Output charge counts str() form: list/map/fn/bool/nil.
        compare(unified, tmp, "output_charge_forms",
            AGENT.format(clauses="output_bytes 40", caps="") +
            "fn helper() -> int { return 1; }\n"
            "fn main() -> int {\n"
            "  print([1, 2, 3], map(), true, nil);\n"
            "  print(\"x\");\n"
            "  return 0;\n}\n")

        # Memory budget: doubling string crosses 256 KiB.
        compare(unified, tmp, "memory_budget",
            AGENT.format(clauses="memory_kb 256, ops 1000000",
                         caps="") +
            "fn main() -> int {\n"
            "  var s: str = \"0123456789abcdef\";\n"
            "  var i: int = 0;\n"
            "  while (i < 40) { s = s + s; i = i + 1; }\n"
            "  print(len(s));\n"
            "  return 0;\n}\n")

        # Sleep past deadline refused before sleeping.
        compare(unified, tmp, "sleep_deadline",
            AGENT.format(clauses="time_ms 50", caps="") +
            "fn main() -> int {\n"
            "  print(sleep_ms(10));\n"
            "  print(sleep_ms(100000));\n"
            "  return 0;\n}\n")

        # Time budget in a busy loop. General crosses in real time;
        # the emulator clock advances per QPC call.
        compare(unified, tmp, "time_budget",
            AGENT.format(clauses="time_ms 30, ops 2000000000",
                         caps="") +
            "fn main() -> int {\n"
            "  var i: int = 0;\n"
            "  while (true) { i = i + 1; }\n"
            "  return i;\n}\n",
            qpc_step=200_000, stderr_time_line=True)

        # Audit file ops: ok and error outcomes, escapes in target.
        compare(unified, tmp, "audit_file_ops",
            AGENT.format(clauses="seed 7",
                         caps='file_read ".", file_write ".", env') +
            "fn main() -> int {\n"
            "  print(try_write_text(\"a.txt\", \"hello\"));\n"
            "  append_text(\"a.txt\", \" world\");\n"
            "  print(try_read_text(\"a.txt\"));\n"
            "  print(try_read_text(\"missing.txt\"));\n"
            "  print(file_exists(\"a.txt\"));\n"
            "  print(try_write_text(env(\"NOD3_PATH\"), \"q\"));\n"
            "  print(env(\"NOD3_CASE\"));\n"
            "  print(try_set_env(\"NOD3_CASE\", \"changed\"));\n"
            "  print(env(\"NOD3_CASE\"));\n"
            "  return 0;\n}\n",
            env={"NOD3_CASE": "initial", "NOD3_PATH": 'quo"te.txt'})

        # append_text / write_text / read_text fatal forms audited
        # on success; missing read_text is fatal with no record.
        compare(unified, tmp, "audit_fatal_read",
            AGENT.format(clauses="seed 7",
                         caps='file_read ".", file_write "."') +
            "fn main() -> int {\n"
            "  write_text(\"b.txt\", \"x\");\n"
            "  append_text(\"b.txt\", \"y\");\n"
            "  print(read_text(\"b.txt\"));\n"
            "  print(read_text(\"nope.txt\"));\n"
            "  return 0;\n}\n", stderr_identical=False)

        # Directory/stat/rename/remove/lock/atomic/bytes effects.
        compare(unified, tmp, "audit_fs_effects",
            AGENT.format(clauses="seed 7",
                         caps='file_read ".", file_write "."') +
            "fn main() -> int {\n"
            "  print(try_mkdir(\"sub\"));\n"
            "  print(try_write_text(\"sub/one.txt\", \"1\"));\n"
            "  let listing: map = try_list_dir(\"sub\");\n"
            "  print(listing[\"ok\"], len(listing[\"value\"]),"
            " listing[\"value\"][0]);\n"
            "  let st: map = try_stat(\"sub/one.txt\");\n"
            "  print(st[\"ok\"], st[\"value\"][\"size\"],"
            " st[\"value\"][\"is_dir\"]);\n"
            "  print(try_rename(\"sub/one.txt\", \"sub/two.txt\"));\n"
            "  print(try_claim_file_lock(\"lock.txt\", 1000));\n"
            "  print(try_write_text_atomic(\"atom.txt\", \"A\"));\n"
            "  print(try_write_bytes(\"bin.dat\", [104, 105]));\n"
            "  print(try_read_bytes(\"bin.dat\"));\n"
            "  print(try_remove_file(\"sub/two.txt\"));\n"
            "  print(try_remove_dir(\"sub\"));\n"
            "  return 0;\n}\n")

        # stdin/cwd effects. (getpid needs the process capability,
        # which agent mode refuses at compile time.)
        compare(unified, tmp, "audit_stdin_cwd_pid",
            AGENT.format(clauses="seed 7", caps="env, stdin, file_read \".\"") +
            "fn main() -> int {\n"
            "  print(read_stdin());\n"
            "  print(try_cwd());\n"
            "  return 0;\n}\n",
            stdin=b"line from stdin\n")

        # Dynamic path escape: denied, target "" in audit, secret
        # untouched.
        compare(unified, tmp, "dynamic_path_denied",
            AGENT.format(clauses="seed 7",
                         caps='file_read "data", file_write "data"') +
            "fn main() -> int {\n"
            "  let a: list = args();\n"
            "  print(try_read_text(a[0]));\n"
            "  print(try_write_text(a[0], \"pwned\"));\n"
            "  return 0;\n}\n",
            files={"secret.txt": b"topsecret", "data/keep.txt": b"k"},
            dirs=["data"], args=["../secret.txt"])

        # Dynamic host denied for connect and listen.
        compare(unified, tmp, "dynamic_host_denied",
            AGENT.format(clauses='seed 7, host "127.0.0.1"',
                         caps="network") +
            "fn main() -> int {\n"
            "  let a: list = args();\n"
            "  print(try_tcp_connect(a[0], 9, 100));\n"
            "  print(try_tcp_listen(a[0], 0));\n"
            "  return 0;\n}\n",
            args=["evil.example.com"])

        # Allowed TCP echo: real fixture for General, canned PONG
        # for the emulator.
        fixture = Fixture().start()
        compare(unified, tmp, "tcp_allowed_echo",
            AGENT.format(clauses='seed 7, host "127.0.0.1"',
                         caps="network, env") +
            "fn main() -> int {\n"
            "  let port_num: int ="
            " try_parse_int(env(\"NOD3_CASE_PORT\"))[\"value\"];\n"
            "  let conn: map = try_tcp_connect(\"127.0.0.1\", port_num,"
            " 2000);\n"
            "  print(conn[\"ok\"]);\n"
            "  let h: int = conn[\"value\"];\n"
            "  print(try_tcp_send(h, \"PING\\n\", 2000));\n"
            "  print(try_tcp_recv(h, 64, 2000));\n"
            "  print(try_tcp_close(h));\n"
            "  return 0;\n}\n",
            env={"NOD3_CASE_PORT": str(fixture.port)})

        # Effect after deadline: budget error, no file, no audit
        # record for the refused effect. Sleep inside budget, then
        # busy-wait past it via ops ticks on General (real time)
        # and QPC steps in the emulator.
        compare(unified, tmp, "effect_after_deadline",
            AGENT.format(clauses="time_ms 40, ops 2000000000",
                         caps='file_write "."') +
            "fn main() -> int {\n"
            "  print(try_write_text(\"early.txt\", \"e\"));\n"
            "  var i: int = 0;\n"
            "  while (true) {\n"
            "    i = i + 1;\n"
            "    if (i > 200000000) { break; }\n"
            "  }\n"
            "  print(try_write_text(\"late.txt\", \"l\"));\n"
            "  return 0;\n}\n",
            qpc_step=200_000, stderr_time_line=True)

        # exit() after deadline becomes budget error, not exit code.
        compare(unified, tmp, "exit_after_deadline",
            AGENT.format(clauses="time_ms 40, ops 2000000000",
                         caps="") +
            "fn main() -> int {\n"
            "  var i: int = 0;\n"
            "  while (true) {\n"
            "    i = i + 1;\n"
            "    if (i > 200000000) { break; }\n"
            "  }\n"
            "  exit(7);\n"
            "  return 0;\n}\n",
            qpc_step=200_000, stderr_time_line=True)

        # Recursion depth: identical error and 12-frame trace.
        compare(unified, tmp, "recursion_depth",
            AGENT.format(clauses="ops 1000000", caps="") +
            "fn dive(n: int) -> int { return dive(n + 1); }\n"
            "fn main() -> int { print(dive(0)); return 0; }\n")

        # Audit tamper: program rewrites NOD3_AUDIT_FILE in its own
        # environment; the supervisor register keeps recording.
        compare(unified, tmp, "audit_tamper",
            AGENT.format(clauses="seed 7",
                         caps='file_write ".", env') +
            "fn main() -> int {\n"
            "  print(try_set_env(\"NOD3_AUDIT_FILE\", \"evil.log\"));\n"
            "  print(try_write_text(\"after.txt\", \"a\"));\n"
            "  return 0;\n}\n")

        # No audit env: identical behavior, no audit file.
        compare(unified, tmp, "no_audit_env",
            AGENT.format(clauses="seed 7",
                         caps='file_write "."') +
            "fn main() -> int {\n"
            "  print(try_write_text(\"x.txt\", \"x\"));\n"
            "  return 0;\n}\n",
            audit=False)

        # Hostile literals refused at compile time on both sides.
        for label, src in [
            ("hostile_literal_path",
             AGENT.format(clauses="seed 7",
                          caps='file_read "data"') +
             "fn main() -> int {\n"
             "  print(try_read_text(\"../secret.txt\"));\n"
             "  return 0;\n}\n"),
            ("hostile_literal_host",
             AGENT.format(clauses='seed 7, host "127.0.0.1"',
                          caps="network") +
             "fn main() -> int {\n"
             "  print(try_tcp_connect(\"evil.example.com\", 80,"
             " 100));\n"
             "  return 0;\n}\n"),
        ]:
            case = tmp / label; case.mkdir()
            prog = case / "prog.n3"; prog.write_text(src)
            gen = subprocess.run(
                [sys.executable, str(ROOT / "tools/nod3.py"),
                 "check", str(prog)],
                capture_output=True, text=True,
                env=dict(os.environ, NOD3_HOME=str(ROOT)))
            exe = case / "prog.exe"
            emit = subprocess.run(
                [str(unified), "--ir79-native-auto-gc-aslr-unwind",
                 str(prog), str(exe)],
                capture_output=True, text=True)
            ok(gen.returncode != 0 and emit.returncode != 0
               and not exe.exists(), label,
               f"general={gen.returncode} {gen.stderr!r} "
               f"pe={emit.returncode} {emit.stderr!r}")

        # Other native profiles still refuse agent, no exe.
        case = tmp / "profile_refusal"; case.mkdir()
        prog = case / "prog.n3"
        prog.write_text(
            AGENT.format(clauses="seed 7", caps="") +
            "fn main() -> int { print(1); return 0; }\n")
        for profile in ["--ir43-native-tagged",
                        "--ir59-native-auto-gc",
                        "--ir76-native-aslr-unwind",
                        "--ir80-native-unicode-files",
                        "--ir36-native", "--ir36-c11"]:
            exe = case / "prog.exe"
            if exe.exists():
                exe.unlink()
            emit = subprocess.run(
                [str(unified), profile, str(prog),
                 str(exe if profile != "--ir36-c11"
                     else case / "prog.c")],
                capture_output=True, text=True)
            ok(emit.returncode != 0 and not exe.exists()
               and "IR79" in emit.stderr,
               f"refuse_{profile}", emit.stderr)

        # Benign non-agent program still emits and runs.
        compare(unified, tmp, "benign_non_agent",
            "fn main() -> int { print(\"plain\", 6 * 7);"
            " return 0; }\n", audit=False)

    print(f"superare2_pe64_agent_integration: {PASS} PASS")

if __name__ == "__main__":
    main()
