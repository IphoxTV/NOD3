#!/usr/bin/env python3
"""Blocco B: 3D hardening unit + declared-pack stub proof.

Two layers, honestly separated:

1. Everywhere: tests/blocco_b_unit.n3 (all-plane clipping,
   near-plane textured cut, duplicate clip vertices, forged
   textures, caller-mutation immunity, tiny near plane).

2. Linux only: the Windows/macOS declared paths
   (examples/general/native_audio_winmm.n3,
   native_audio_cocoa.n3, native_gl_wgl.n3,
   native_gl_cocoa.n3) are executed for real against stub
   shared libraries (libwinmm/libobjc/libuser32/libgdi32/
   libopengl32/libOpenGL) placed on LD_LIBRARY_PATH. The stubs
   record every call and argument, verify the WAV bytes and
   the PIXELFORMATDESCRIPTOR / NSOpenGL attribute arrays, and
   can be switched into failure modes (no device, NSSound init
   failure, no pixel format, no GL context) to prove the
   defined exit-2 paths.

What the stubs prove: the NOD3 side -- declaration signatures,
argument marshaling, call sequence, flags/selectors, and the
error handling around them. What they do NOT prove: WinMM,
NSSound, WGL or NSOpenGL themselves. That runtime proof is
tests/blocco_a_integration.py on the Windows/macOS CI jobs.
A stub renderer string says "stub-not-a-gpu" on purpose.

The objc stub needs objc_msgSend to return pointer, BOOL and
double through one symbol, so it is a small x86-64 assembly
trampoline over a C helper; on other architectures the stub
layer is skipped (the unit layer still runs).
"""
from __future__ import annotations

import os
import pathlib
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
CHECKS = 0
SKIPS = 0


def check(name, cond, detail=""):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(f"{name}: {detail}")
    print(f"ok {name}")


def skip(name, why):
    global SKIPS
    SKIPS += 1
    print(f"skip {name}: {why}")


STUB_COMMON = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void stub_log(const char* line) {
    const char* path = getenv("NOD3_STUB_LOG");
    if (!path) return;
    FILE* f = fopen(path, "a");
    if (!f) return;
    fprintf(f, "%s\n", line);
    fclose(f);
}
static int stub_mode_is(const char* mode) {
    const char* m = getenv("NOD3_STUB_MODE");
    return m && strcmp(m, mode) == 0;
}
'''

WINMM_STUB = STUB_COMMON + r'''
unsigned int waveOutGetNumDevs(void) {
    stub_log("waveOutGetNumDevs");
    return stub_mode_is("nodev") ? 0u : 2u;
}
int PlaySoundA(const char* path, void* module, unsigned flags) {
    char buf[512];
    int riff = 0;
    long bytes = -1;
    FILE* f = path ? fopen(path, "rb") : NULL;
    if (f) {
        char head[4] = {0, 0, 0, 0};
        if (fread(head, 1, 4, f) == 4 &&
            memcmp(head, "RIFF", 4) == 0) riff = 1;
        fseek(f, 0, SEEK_END);
        bytes = ftell(f);
        fclose(f);
    }
    snprintf(buf, sizeof(buf),
             "PlaySoundA path=%s module=%s flags=%u riff=%d "
             "bytes=%ld",
             path ? path : "(null)",
             module ? "nonnull" : "null", flags, riff, bytes);
    stub_log(buf);
    return stub_mode_is("nodev") ? 0 : 1;
}
'''

OBJC_STUB = STUB_COMMON + r'''
static char class_names[8][64];
static int nclasses = 0;
void* objc_getClass(const char* name) {
    char buf[128];
    snprintf(buf, sizeof(buf), "objc_getClass %s", name);
    stub_log(buf);
    for (int i = 0; i < nclasses; i++)
        if (strcmp(class_names[i], name) == 0)
            return class_names[i];
    if (nclasses < 8) {
        snprintf(class_names[nclasses], 64, "%s", name);
        return class_names[nclasses++];
    }
    return NULL;
}
void* sel_registerName(const char* name) {
    return (void*)name; /* selector = its name string */
}
/* Called by the asm trampoline: returns the pointer/BOOL/int
   result in rax and writes the double result for xmm0. */
void* stub_msg(void* obj, const char* sel, void* a1, void* a2,
               double* dbl) {
    char buf[640];
    *dbl = 0.0;
    if (strcmp(sel, "alloc") == 0) {
        snprintf(buf, sizeof(buf), "msg alloc class=%s",
                 (const char*)obj);
        stub_log(buf);
        return obj; /* instance sentinel = class name */
    }
    if (strcmp(sel, "stringWithUTF8String:") == 0) {
        snprintf(buf, sizeof(buf),
                 "msg stringWithUTF8String: %s",
                 (const char*)a1);
        stub_log(buf);
        return a1;
    }
    if (strcmp(sel, "initWithContentsOfFile:byReference:") == 0) {
        snprintf(buf, sizeof(buf),
                 "msg initWithContentsOfFile: %s byReference=%ld",
                 (const char*)a1, (long)a2);
        stub_log(buf);
        if (stub_mode_is("initfail")) return NULL;
        return obj;
    }
    if (strcmp(sel, "duration") == 0) {
        stub_log("msg duration");
        *dbl = 0.25;
        return NULL;
    }
    if (strcmp(sel, "play") == 0 ||
        strcmp(sel, "isPlaying") == 0) {
        snprintf(buf, sizeof(buf), "msg %s", sel);
        stub_log(buf);
        return (void*)(long)1;
    }
    if (strcmp(sel, "initWithAttributes:") == 0) {
        const unsigned int* at = (const unsigned int*)a1;
        snprintf(buf, sizeof(buf),
                 "msg initWithAttributes: %u %u %u %u %u %u",
                 at[0], at[1], at[2], at[3], at[4], at[5]);
        stub_log(buf);
        return obj;
    }
    if (strcmp(sel, "initWithFormat:shareContext:") == 0) {
        snprintf(buf, sizeof(buf),
                 "msg initWithFormat: %s shareContext=%s",
                 a1 ? "nonnull" : "null",
                 a2 ? "nonnull" : "null");
        stub_log(buf);
        if (stub_mode_is("badctx")) return NULL;
        return obj;
    }
    snprintf(buf, sizeof(buf), "msg %s arg=%s", sel,
             a1 ? "nonnull" : "null");
    stub_log(buf);
    return NULL;
}
'''

OBJC_ASM = r'''
    .globl objc_msgSend
    .type objc_msgSend, @function
objc_msgSend:
    push %rbp
    mov %rsp, %rbp
    sub $32, %rsp
    lea -24(%rbp), %r8
    call stub_msg
    movsd -24(%rbp), %xmm0
    leave
    ret
    .section .note.GNU-stack,"",@progbits
'''

WGL_STUB = STUB_COMMON + r'''
void* GetDC(void* hwnd) {
    char buf[128];
    snprintf(buf, sizeof(buf), "GetDC hwnd=%s",
             hwnd ? "nonnull" : "null");
    stub_log(buf);
    return (void*)(long)0xDC;
}
int ChoosePixelFormat(void* dc, const unsigned char* pfd) {
    char buf[256];
    snprintf(buf, sizeof(buf),
             "ChoosePixelFormat dc=%s nSize=%d nVersion=%d "
             "dwFlags=%d iPixelType=%d cColorBits=%d "
             "cDepthBits=%d",
             dc ? "nonnull" : "null",
             pfd[0] | (pfd[1] << 8), pfd[2] | (pfd[3] << 8),
             pfd[4], pfd[8], pfd[9], pfd[23]);
    stub_log(buf);
    return stub_mode_is("badpf") ? 0 : 7;
}
int SetPixelFormat(void* dc, int format,
                   const unsigned char* pfd) {
    char buf[128];
    (void)dc; (void)pfd;
    snprintf(buf, sizeof(buf), "SetPixelFormat format=%d",
             format);
    stub_log(buf);
    return 1;
}
int SwapBuffers(void* dc) {
    (void)dc;
    stub_log("SwapBuffers");
    return 1;
}
'''

GL_STUB = STUB_COMMON + r'''
void* wglCreateContext(void* dc) {
    char buf[96];
    snprintf(buf, sizeof(buf), "wglCreateContext dc=%s",
             dc ? "nonnull" : "null");
    stub_log(buf);
    return (void*)(long)0xC7;
}
int wglMakeCurrent(void* dc, void* ctx) {
    char buf[96];
    snprintf(buf, sizeof(buf),
             "wglMakeCurrent dc=%s ctx=%s",
             dc ? "nonnull" : "null",
             ctx ? "nonnull" : "null");
    stub_log(buf);
    return 1;
}
void glClearColor(float r, float g, float b, float a) {
    char buf[128];
    snprintf(buf, sizeof(buf), "glClearColor %.1f %.1f %.1f %.1f",
             r, g, b, a);
    stub_log(buf);
}
void glClear(unsigned mask) {
    char buf[64];
    snprintf(buf, sizeof(buf), "glClear %u", mask);
    stub_log(buf);
}
void glViewport(int x, int y, int w, int h) {
    char buf[96];
    snprintf(buf, sizeof(buf), "glViewport %d %d %d %d",
             x, y, w, h);
    stub_log(buf);
}
void glBegin(unsigned mode) {
    char buf[64];
    snprintf(buf, sizeof(buf), "glBegin %u", mode);
    stub_log(buf);
}
void glColor3f(float r, float g, float b) {
    char buf[96];
    snprintf(buf, sizeof(buf), "glColor3f %.1f %.1f %.1f",
             r, g, b);
    stub_log(buf);
}
void glVertex3f(float x, float y, float z) {
    char buf[96];
    snprintf(buf, sizeof(buf), "glVertex3f %.1f %.1f %.1f",
             x, y, z);
    stub_log(buf);
}
void glEnd(void) { stub_log("glEnd"); }
void glFlush(void) { stub_log("glFlush"); }
void glFinish(void) { stub_log("glFinish"); }
int glGetError(void) { stub_log("glGetError"); return 0; }
const char* glGetString(unsigned name) {
    char buf[64];
    snprintf(buf, sizeof(buf), "glGetString %u", name);
    stub_log(buf);
    return name == 7937 ? "stub-not-a-gpu"
                        : "StubGL 1.1 (blocco B)";
}
void glReadPixels(int x, int y, int w, int h, unsigned format,
                  unsigned type, unsigned char* buf) {
    char line[128];
    snprintf(line, sizeof(line),
             "glReadPixels %d %d %d %d %u %u",
             x, y, w, h, format, type);
    stub_log(line);
    /* Full-frame read = red triangle area; the 1x1 top-corner
       read = blue clear color, matching the examples' memcmp. */
    unsigned char px[3] = {255, 0, 0};
    if (w == 1 && h == 1) { px[0] = 0; px[2] = 255; }
    for (int i = 0; i < w * h; i++) {
        buf[i * 3] = px[0];
        buf[i * 3 + 1] = px[1];
        buf[i * 3 + 2] = px[2];
    }
}
'''


class Builder:
    def __init__(self, tmp):
        self.tmp = tmp
        self.env = {**os.environ, "NOD3_HOME": str(ROOT)}

    def build(self, source, name):
        exe = self.tmp / name
        p = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"),
             "build", str(source), "-o", str(exe)],
            env=self.env, text=True, capture_output=True,
            timeout=900)
        assert p.returncode == 0, (p.stdout, p.stderr)
        return exe


def build_stubs(tmp):
    cc = shutil.which("cc") or shutil.which("gcc") \
        or shutil.which("clang")
    if not cc:
        return None
    stubdir = tmp / "stubs"
    stubdir.mkdir()
    sources = {
        "winmm": WINMM_STUB,
        "objc": OBJC_STUB,
        "user32": WGL_STUB,
        "gdi32": WGL_STUB,
        "opengl32": GL_STUB,
        "OpenGL": GL_STUB,
    }
    for name, text in sources.items():
        src = stubdir / f"{name}.c"
        src.write_text(text)
        cmd = [cc, "-shared", "-fPIC", "-O1", str(src),
               "-o", str(stubdir / f"lib{name}.so")]
        if name == "objc":
            asm = stubdir / "objc_msgSend.S"
            asm.write_text(OBJC_ASM)
            cmd.insert(4, str(asm))
        p = subprocess.run(cmd, text=True, capture_output=True,
                           timeout=300)
        assert p.returncode == 0, (name, p.stderr)
    return stubdir


def run_stubbed(exe, tmp, stubdir, mode="", xvfb=False):
    log = tmp / f"log-{exe.name}-{mode or 'ok'}.txt"
    if log.exists():
        log.unlink()
    env = {**os.environ, "NOD3_HOME": str(ROOT),
           "LD_LIBRARY_PATH": str(stubdir),
           "NOD3_STUB_LOG": str(log),
           "NOD3_STUB_MODE": mode}
    cmd = [str(exe)]
    if xvfb:
        cmd = ["xvfb-run", "-a", str(exe)]
    p = subprocess.run(cmd, cwd=tmp, env=env, text=True,
                       capture_output=True, timeout=300)
    logged = log.read_text() if log.exists() else ""
    return p, logged


def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        builder = Builder(tmp)

        unit = builder.build(ROOT / "tests/blocco_b_unit.n3",
                             "blocco_b_unit")
        p = subprocess.run([str(unit)], cwd=tmp,
                           env=builder.env, text=True,
                           capture_output=True, timeout=300)
        print(p.stdout)
        passes = [ln for ln in p.stdout.splitlines()
                  if ln.startswith("PASS ")]
        check("blocco_b unit passes",
              p.returncode == 0 and "failures 0" in p.stdout
              and len(passes) >= 18, p.stderr)

        if not sys.platform.startswith("linux"):
            skip("stub layer", "Linux LD_LIBRARY_PATH stubs; "
                 "real WinMM/NSSound/WGL/NSOpenGL proof is "
                 "blocco_a on that platform's CI job")
            print(f"blocco_b: {CHECKS} checks, {SKIPS} skips, "
                  "all ok")
            return
        if platform.machine() not in ("x86_64", "AMD64"):
            skip("stub layer", "objc_msgSend trampoline is "
                 "x86-64; unit layer already ran")
            print(f"blocco_b: {CHECKS} checks, {SKIPS} skips, "
                  "all ok")
            return
        stubdir = build_stubs(tmp)
        if stubdir is None:
            skip("stub layer", "no C compiler")
            print(f"blocco_b: {CHECKS} checks, {SKIPS} skips, "
                  "all ok")
            return

        # --- WinMM audio (Windows declared path, stubbed) ---
        exe = builder.build(
            ROOT / "examples/general/native_audio_winmm.n3",
            "native_audio_winmm")
        p, log = run_stubbed(exe, tmp, stubdir)
        check("winmm stub plays",
              p.returncode == 0 and "played true devices 2"
              in p.stdout, p.stdout + p.stderr + log)
        check("winmm stub args",
              "waveOutGetNumDevs" in log
              and "PlaySoundA path=nod3_tone.wav module=null "
                  "flags=131074 riff=1" in log, log)
        p, log = run_stubbed(exe, tmp, stubdir, mode="nodev")
        check("winmm stub no-device is defined exit 2",
              p.returncode == 2
              and "played false devices 0" in p.stdout,
              p.stdout + p.stderr + log)

        # --- NSSound audio (macOS declared path, stubbed) ---
        exe = builder.build(
            ROOT / "examples/general/native_audio_cocoa.n3",
            "native_audio_cocoa")
        p, log = run_stubbed(exe, tmp, stubdir)
        check("nssound stub plays",
              p.returncode == 0 and "played true playing true"
              in p.stdout and "duration 0.25" in p.stdout,
              p.stdout + p.stderr + log)
        check("nssound stub selectors",
              "objc_getClass NSString" in log
              and "objc_getClass NSSound" in log
              and "initWithContentsOfFile:" in log
              and "nod3_tone.wav byReference=0" in log
              and "msg duration" in log and "msg play" in log
              and "msg isPlaying" in log and "msg stop" in log,
              log)
        p, log = run_stubbed(exe, tmp, stubdir, mode="initfail")
        check("nssound stub init failure is defined exit 2",
              p.returncode == 2
              and "NSSound init failed" in p.stdout,
              p.stdout + p.stderr + log)

        # --- WGL + NSOpenGL (need a real pack window: Xvfb) ---
        if not shutil.which("xvfb-run"):
            skip("wgl/nsopengl stubs", "xvfb-run not installed")
            print(f"blocco_b: {CHECKS} checks, {SKIPS} skips, "
                  "all ok")
            return
        exe = builder.build(
            ROOT / "examples/general/native_gl_wgl.n3",
            "native_gl_wgl")
        p, log = run_stubbed(exe, tmp, stubdir, xvfb=True)
        check("wgl stub pixels exact",
              p.returncode == 0
              and "gl renderer stub-not-a-gpu" in p.stdout
              and "gl pixels red true blue true error 0"
              in p.stdout, p.stdout + p.stderr + log)
        check("wgl stub pfd and sequence",
              "GetDC hwnd=nonnull" in log
              and "ChoosePixelFormat dc=nonnull nSize=40 "
                  "nVersion=1 dwFlags=37 iPixelType=0 "
                  "cColorBits=32 cDepthBits=24" in log
              and "SetPixelFormat format=7" in log
              and "wglCreateContext dc=nonnull" in log
              and "wglMakeCurrent dc=nonnull ctx=nonnull" in log
              and log.count("glVertex3f") == 3
              and "glReadPixels 0 0 64 64 6407 5121" in log
              and "glReadPixels 0 63 1 1 6407 5121" in log
              and "SwapBuffers" in log, log)
        p, log = run_stubbed(exe, tmp, stubdir, mode="badpf",
                             xvfb=True)
        check("wgl stub no pixel format is defined exit 2",
              p.returncode == 2
              and "gl unavailable: pixel format failed"
              in p.stdout, p.stdout + p.stderr + log)

        exe = builder.build(
            ROOT / "examples/general/native_gl_cocoa.n3",
            "native_gl_cocoa")
        p, log = run_stubbed(exe, tmp, stubdir, xvfb=True)
        check("nsopengl stub pixels exact",
              p.returncode == 0
              and "gl renderer stub-not-a-gpu" in p.stdout
              and "gl pixels red true blue true error 0"
              in p.stdout, p.stdout + p.stderr + log)
        check("nsopengl stub attribs and sequence",
              "objc_getClass NSOpenGLPixelFormat" in log
              and "msg initWithAttributes: 5 8 32 12 24 0"
                  in log
              and "objc_getClass NSOpenGLContext" in log
              and "msg initWithFormat: nonnull "
                  "shareContext=null" in log
              and "msg setView: arg=nonnull" in log
              and "msg makeCurrentContext" in log
              and log.count("glVertex3f") == 3
              and "msg flushBuffer" in log, log)
        p, log = run_stubbed(exe, tmp, stubdir, mode="badctx",
                             xvfb=True)
        check("nsopengl stub no context is defined exit 2",
              p.returncode == 2
              and "gl unavailable: NSOpenGLContext failed"
              in p.stdout, p.stdout + p.stderr + log)

    print(f"blocco_b: {CHECKS} checks, {SKIPS} skips, all ok")


if __name__ == "__main__":
    main()
