#!/usr/bin/env python3
"""Blocco A integration: macOS Cocoa window, 3D homogeneous
clipping + textures, OpenGL via typed FFI, system audio paths.

What runs where (the CI matrix in .github/workflows/ci.yml runs
this file on Linux GCC/Clang, macOS Clang and Windows MSVC):

- Everywhere: the gfx3d unit program (clip planes, sampler,
  perspective-correct uv, flat-scene hash anchors), `check` of
  the five native examples, NOD3_GFX_HEADLESS=1 fallback, and a
  syntax compile of all four window-backend branches
  (cocoa/x11/win32/headless) where a gcc-style compiler exists.
  The Cocoa branch additionally runs against a stub
  objc/AppKit/CoreGraphics (fallback refusals, main-thread
  guard, event translation, present blit, close edge) and is
  cross-compiled to arm64/x86_64 Mach-O objects where clang
  has the Darwin targets -- local evidence for the logic and
  the ABI, not a substitute for the macOS CI window probe.
- Linux: X11 window + GLX OpenGL under Xvfb when present
  (defined window_unavailable without a display), ALSA null
  playback or the defined unavailable error.
- macOS: real Cocoa window (backend "cocoa", native handle),
  NSOpenGL example, NSSound example. The macOS CI job is
  non-blocking (runner scarcity), so a failure here is visible
  evidence, not a silent pass.
- Windows: real Win32 window, WGL example and WinMM example;
  a missing audio device / pixel format is the defined exit 2
  with its message, never a crash.

Programs are built through tools/nod3.py so MSVC/clang/gcc all
take the supported path."""
from __future__ import annotations

import importlib.util
import os
import pathlib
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


class Builder:
    def __init__(self, tmp: pathlib.Path):
        self.tmp = tmp
        self.env = {**os.environ, "NOD3_HOME": str(ROOT)}
        self.exe_suffix = ".exe" if os.name == "nt" else ""

    def build(self, source: pathlib.Path, name: str) -> pathlib.Path:
        exe = self.tmp / (name + self.exe_suffix)
        p = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "build",
             str(source), "-o", str(exe)],
            env=self.env, text=True, capture_output=True,
            timeout=900)
        assert p.returncode == 0, (p.stdout, p.stderr)
        return exe

    def build_text(self, text: str, name: str) -> pathlib.Path:
        source = self.tmp / f"{name}.n3"
        source.write_text(text)
        return self.build(source, name)

    def run(self, exe, *args, cwd=None, env=None, timeout=300):
        return subprocess.run(
            [str(exe), *args], cwd=cwd or self.tmp,
            env=env or self.env, text=True,
            capture_output=True, timeout=timeout)


WINDOW = r'''
import "std/graphics.n3";
capabilities graphics;
fn main() -> int {
    let argv = args();
    var mode: str = "window";
    if (len(argv) > 0) { mode = argv[0]; }
    let opened: map = gfx_open(320, 200, "Blocco A", mode);
    if (not opened["ok"]) {
        print("open_error", opened["error"]);
        return 2;
    }
    let handle: int = opened["value"]["handle"];
    print("backend", opened["value"]["backend"],
          "window", opened["value"]["window"],
          "native_handle", opened["value"]["native_handle"],
          "native_aux", opened["value"]["native_aux"]);
    var frame: int = 0;
    while (frame < 5) {
        gfx_draw(handle, list(
            list("clear", 16, 24, 40),
            list("rect", 20 + frame * 10, 60, 80, 50,
                 220, 80, 60),
            list("text", 12, 10, 2, 255, 255, 255,
                 "BLOCCO A")));
        let presented: map = gfx_present(handle);
        if (not presented["ok"]) {
            print("present_error", presented["error"]);
            return 2;
        }
        frame = frame + 1;
    }
    print("frames", frame, "close", gfx_close(handle)["ok"]);
    return 0;
}
'''

BRANCH_HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#ifdef STUB_WIN
#include "windows.h"
#include <wchar.h>
#endif
#define N3G_COLD static
enum { N3G_NIL, N3G_NUMBER, N3G_STRING, N3G_LIST, N3G_MAP,
       N3G_BOOL };
typedef struct N3GValue N3GValue;
typedef struct { size_t len; N3GValue* data; } N3GList;
struct N3GValue { int kind; union { double number;
    const char* str; N3GList* list; int boolean; } as; };
N3GValue n3g_map(void); N3GValue n3g_list(void);
N3GValue n3g_nil(void); N3GValue n3g_str(const char*);
N3GValue n3g_num(double); N3GValue n3g_bool(int);
void n3g_set(N3GValue, N3GValue, N3GValue);
void n3g_push(N3GValue, N3GValue);
N3GValue n3g_io_result(int, N3GValue, const char*);
const char* n3g_copy(const char*);
FILE* n3g_fopen(const char*, const char*);
void* n3g_native_open(const char*);
void* n3g_native_open_candidate(const char*);
void* n3g_native_sym(void*, const char*);
#ifdef STUB_WIN
wchar_t* n3g_utf8_to_wide(const char*);
#endif
#include "nod3_pack_graphics.h"
int main(void) { return 0; }
'''


def branch_compiles(builder: Builder):
    """Syntax/type compile of every window branch on this host.
    Proves the branches parse as C11 -Werror; runtime proof is
    the per-platform window probe (and CI on that platform)."""
    if os.name == "nt":
        skip("branch compiles", "gcc-style compiler not assumed "
             "on Windows; MSVC builds the win32 branch for real")
        return
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        skip("branch compiles", "no C compiler")
        return
    stub_dir = builder.tmp / "winstub"
    stub_dir.mkdir(exist_ok=True)
    spec = importlib.util.spec_from_file_location(
        "sistema_gui", ROOT / "tests/sistema_gui_integration.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    (stub_dir / "windows.h").write_text(module.WIN32_STUB)
    harness = stub_dir / "harness.c"
    harness.write_text(BRANCH_HARNESS)
    for name, defs in [("x11", []), ("cocoa", ["-D__APPLE__"]),
                       ("headless", ["-D__wasi__"]),
                       ("win32", ["-D_WIN32", "-DSTUB_WIN"])]:
        p = subprocess.run(
            [cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-Wno-unused-function", *defs, f"-I{stub_dir}",
             f"-I{ROOT / 'include'}", "-c", str(harness),
             "-o", str(stub_dir / f"harness-{name}.o")],
            text=True, capture_output=True, timeout=300)
        check(f"{name} branch compiles (stub SDK)",
              p.returncode == 0, p.stderr)


COCOA_STUB_HARNESS = r"""
/* Stub objc/AppKit/CoreGraphics runtime for the Cocoa branch:
   selectors and classes are their name strings, the loader and
   every framework function are fakes with counters, so the
   fallback refusals and the present/translate logic run on
   any host. Scenario is argv[1]; each run is a fresh process
   because the backend caches its load attempt. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <math.h>
#include <stdint.h>
#define N3G_COLD static
enum { N3G_NIL, N3G_NUMBER, N3G_STRING, N3G_LIST, N3G_MAP,
       N3G_BOOL };
typedef struct N3GValue N3GValue;
typedef struct { size_t len; N3GValue* data; } N3GList;
struct N3GValue { int kind; union { double number;
    const char* str; N3GList* list; int boolean; } as; };
typedef struct { char kind[16]; char key[16];
                 int down, x, y, button; } EvRec;
typedef struct { EvRec rec; } MapBox;
static EvRec pushed[16]; static int npushed;
N3GValue n3g_map(void) { N3GValue v; v.kind = N3G_MAP;
    v.as.list = (N3GList*)calloc(1, sizeof(MapBox)); return v; }
N3GValue n3g_list(void) { N3GValue v; v.kind = N3G_LIST;
    v.as.list = NULL; return v; }
N3GValue n3g_nil(void) { N3GValue v; v.kind = N3G_NIL;
    v.as.list = NULL; return v; }
N3GValue n3g_str(const char* s) { N3GValue v;
    v.kind = N3G_STRING; v.as.str = s; return v; }
N3GValue n3g_num(double d) { N3GValue v; v.kind = N3G_NUMBER;
    v.as.number = d; return v; }
N3GValue n3g_bool(int b) { N3GValue v; v.kind = N3G_BOOL;
    v.as.boolean = b; return v; }
void n3g_set(N3GValue m, N3GValue k, N3GValue val) {
    EvRec* r = &((MapBox*)m.as.list)->rec;
    if (!strcmp(k.as.str, "kind"))
        snprintf(r->kind, sizeof(r->kind), "%s", val.as.str);
    else if (!strcmp(k.as.str, "key"))
        snprintf(r->key, sizeof(r->key), "%s", val.as.str);
    else if (!strcmp(k.as.str, "down")) r->down = val.as.boolean;
    else if (!strcmp(k.as.str, "x")) r->x = (int)val.as.number;
    else if (!strcmp(k.as.str, "y")) r->y = (int)val.as.number;
    else if (!strcmp(k.as.str, "button"))
        r->button = (int)val.as.number;
}
void n3g_push(N3GValue list, N3GValue event) { (void)list;
    pushed[npushed++] = ((MapBox*)event.as.list)->rec; }
N3GValue n3g_io_result(int ok, N3GValue v, const char* e) {
    (void)ok; (void)e; return v; }
const char* n3g_copy(const char* s) { return s; }
FILE* n3g_fopen(const char* path, const char* mode) {
    return fopen(path, mode); }

/* Fake framework state. */
static int scenario, main_flag = 1, cg_session_calls;
static char sel_log[8192], class_log[8192];
static int sentinel_obj, dict_obj, bool_obj, key_obj;
static void* on_console_var = &key_obj;
static void log_name(char* log, const char* name) {
    strcat(log, name); strcat(log, ";"); }
static void* fake_get_class(const char* name) {
    log_name(class_log, name); return (void*)name; }
static void* fake_sel(const char* name) { return (void*)name; }
static void* fake_msg(void* self, void* sel, ...) {
    (void)self; log_name(sel_log, (const char*)sel);
    if (!strcmp((const char*)sel, "isMainThread"))
        return (void*)(uintptr_t)main_flag;
    if (!strcmp((const char*)sel, "sharedApplication"))
        return NULL;
    return &sentinel_obj;
}
static void* fake_colorspace(void) { return &sentinel_obj; }
static void fake_release(void* p) { (void)p; }
static void* fake_provider(void* i, const void* d, size_t n,
                           void (*cb)(void*, const void*, size_t)) {
    (void)i; (void)d; (void)n; (void)cb; return &sentinel_obj; }
static void* fake_image(size_t w, size_t h, size_t bpc,
                        size_t bpp, size_t bpr, void* cs,
                        unsigned info, void* prov,
                        const double* dec, signed char interp,
                        int intent) {
    (void)w; (void)h; (void)bpc; (void)bpp; (void)bpr; (void)cs;
    (void)info; (void)prov; (void)dec; (void)interp;
    (void)intent; return &sentinel_obj; }
static void* fake_session(void) { cg_session_calls++;
    if (scenario == 1 || scenario == 4) return NULL;
    return &dict_obj; }
static void* fake_dict_get(void* d, void* k) {
    (void)d; (void)k; return &bool_obj; }
static signed char fake_bool_get(void* b) { (void)b;
    return scenario == 2 ? 0 : 1; }
void* n3g_native_open(const char* lib) { (void)lib; return NULL; }
void* n3g_native_open_candidate(const char* file) {
    if (scenario == 0) return NULL;
    return (void*)file; }
void* n3g_native_sym(void* lib, const char* name) {
    (void)lib;
    if (!strcmp(name, "objc_getClass")) return (void*)fake_get_class;
    if (!strcmp(name, "sel_registerName")) return (void*)fake_sel;
    if (!strcmp(name, "objc_msgSend")) return (void*)fake_msg;
    if (!strcmp(name, "CGColorSpaceCreateDeviceRGB"))
        return (void*)fake_colorspace;
    if (!strcmp(name, "CGImageRelease") ||
        !strcmp(name, "CGDataProviderRelease") ||
        !strcmp(name, "CFRelease")) return (void*)fake_release;
    if (!strcmp(name, "CGDataProviderCreateWithData"))
        return (void*)fake_provider;
    if (!strcmp(name, "CGImageCreate")) return (void*)fake_image;
    if (!strcmp(name, "CGSessionCopyCurrentDictionary"))
        return (void*)fake_session;
    if (!strcmp(name, "kCGSessionOnConsoleKey"))
        return (void*)&on_console_var;
    if (!strcmp(name, "CFDictionaryGetValue"))
        return (void*)fake_dict_get;
    if (!strcmp(name, "CFBooleanGetValue"))
        return (void*)fake_bool_get;
    return NULL;
}
#include "nod3_pack_graphics.h"

/* Scenario 5/6 stubs, swapped into n3g_cocoa.msg_send. */
static N3GCocoaPoint fake_point;
static N3GCocoaPoint stub_point(void* self, void* sel,
                                N3GCocoaPoint p, void* view) {
    (void)self; (void)view;
    if (!strcmp((const char*)sel, "locationInWindow"))
        return fake_point;
    return p; }
static unsigned short fake_keycode;
static void* stub_key(void* self, void* sel, ...) {
    (void)self;
    if (!strcmp((const char*)sel, "keyCode"))
        return (void*)(uintptr_t)fake_keycode;
    if (!strcmp((const char*)sel, "characters"))
        return &sentinel_obj;
    if (!strcmp((const char*)sel, "UTF8String"))
        return (void*)"a";
    return NULL; }
static void* stub_guard(void* self, void* sel, ...) {
    (void)self; log_name(sel_log, (const char*)sel);
    return NULL; } /* isMainThread reads as false */
static int visible_flag = 1, cg_release_calls, provider_calls;
static void* contents_image;
static int layer_obj, image_obj;
static void* stub_present(void* self, void* sel, ...) {
    (void)self; log_name(sel_log, (const char*)sel);
    const char* name = (const char*)sel;
    if (!strcmp(name, "isMainThread")) return (void*)1;
    if (!strcmp(name, "layer")) return &layer_obj;
    if (!strcmp(name, "setContents:")) {
        va_list ap; va_start(ap, sel);
        contents_image = va_arg(ap, void*); va_end(ap);
        return NULL; }
    if (!strcmp(name, "isVisible"))
        return (void*)(uintptr_t)visible_flag;
    if (!strcmp(name, "isMiniaturized")) return NULL;
    if (!strncmp(name, "nextEventMatchingMask", 21)) return NULL;
    if (!strcmp(name, "alloc") || !strcmp(name, "init") ||
        !strcmp(name, "distantPast")) return &sentinel_obj;
    return NULL; }
static unsigned char captured_rgba[4096];
static size_t captured_size;
static void* capture_provider(void* info, const void* data,
                              size_t size,
                              N3GCGDataRelease cb) {
    captured_size = size;
    memcpy(captured_rgba, data, size);
    cb(info, data, size); /* provider owns the copy */
    return &sentinel_obj; }
static size_t img_w, img_h, img_bpc, img_bpp, img_bpr;
static unsigned img_info;
static void* capture_image(size_t w, size_t h, size_t bpc,
                           size_t bpp, size_t bpr, void* cs,
                           unsigned info, void* prov,
                           const double* dec, signed char interp,
                           int intent) {
    (void)cs; (void)prov; (void)dec; (void)interp; (void)intent;
    img_w = w; img_h = h; img_bpc = bpc; img_bpp = bpp;
    img_bpr = bpr; img_info = info; return &image_obj; }
static void count_release(void* p) { (void)p; cg_release_calls++; }
static void count_provider_release(void* p) { (void)p;
    provider_calls++; }

#define CHECK(cond) do { if (!(cond)) { \
    printf("FAIL scenario %d line %d: %s\n", scenario, \
           __LINE__, #cond); return 1; } } while (0)

int main(int argc, char** argv) {
    scenario = argc > 1 ? atoi(argv[1]) : -1;
    N3Gfx g; memset(&g, 0, sizeof(g)); g.w = 320; g.h = 200;
    if (scenario == 0 || scenario == 1 || scenario == 2) {
        /* No loader / no session / not on console: defined
           refusal, no window, NSApplication never touched. */
        CHECK(n3g_gfx_backend_open(&g, "stub") == 0);
        CHECK(g.window == 0 && g.ns_window == NULL);
        CHECK(strstr(class_log, "NSApplication") == NULL);
        CHECK(strstr(sel_log, "sharedApplication") == NULL);
        if (scenario > 0) CHECK(cg_session_calls == 1);
    } else if (scenario == 3) {
        /* On-console session, but sharedApplication fails:
           load refuses, nothing is activated or ordered front. */
        CHECK(n3g_gfx_backend_open(&g, "stub") == 0);
        CHECK(g.window == 0);
        CHECK(strstr(class_log, "NSApplication") != NULL);
        CHECK(strstr(sel_log, "activate") == NULL);
        CHECK(strstr(sel_log, "makeKeyAndOrderFront") == NULL);
    } else if (scenario == 4) {
        /* Off-main open refuses before the session probe and
           is not cached: the main-thread retry reaches it. */
        main_flag = 0;
        CHECK(n3g_gfx_backend_open(&g, "stub") == 0);
        CHECK(cg_session_calls == 0);
        main_flag = 1;
        CHECK(n3g_gfx_backend_open(&g, "stub") == 0);
        CHECK(cg_session_calls == 1);
    } else if (scenario == 5) {
        CHECK(!strcmp(n3g_cocoa_key_name(123), "Left"));
        CHECK(!strcmp(n3g_cocoa_key_name(49), "space"));
        CHECK(!strcmp(n3g_cocoa_key_name(53), "Escape"));
        CHECK(n3g_cocoa_key_name(999) == NULL);
        g.window = 1; g.ns_view = &sentinel_obj;
        n3g_cocoa.s_location = (void*)"locationInWindow";
        n3g_cocoa.s_convert_point = (void*)"convertPoint:fromView:";
        n3g_cocoa.msg_send = (void*)stub_point;
        fake_point.x = 10.7; fake_point.y = 0.2;
        n3g_cocoa_translate(&g, &sentinel_obj, 1);
        fake_point.x = 0.0; fake_point.y = 199.5;
        n3g_cocoa_translate(&g, &sentinel_obj, 5);
        fake_point.x = -1.2; fake_point.y = 200.0;
        n3g_cocoa_translate(&g, &sentinel_obj, 2);
        n3g_cocoa.s_key_code = (void*)"keyCode";
        n3g_cocoa.s_characters = (void*)"characters";
        n3g_cocoa.s_utf8 = (void*)"UTF8String";
        n3g_cocoa.msg_send = (void*)stub_key;
        fake_keycode = 123;
        n3g_cocoa_translate(&g, &sentinel_obj, 10);
        fake_keycode = 0;
        n3g_cocoa_translate(&g, &sentinel_obj, 11);
        n3g_gfx_drain_events(&g, n3g_list());
        CHECK(npushed == 5);
        CHECK(!strcmp(pushed[0].kind, "mouse") &&
              pushed[0].x == 10 && pushed[0].y == 199 &&
              pushed[0].button == 1 && pushed[0].down == 1);
        CHECK(pushed[1].x == 0 && pushed[1].y == 0 &&
              pushed[1].button == 0 && pushed[1].down == 0);
        CHECK(pushed[2].x == -2 && pushed[2].y == -1 &&
              pushed[2].button == 1 && pushed[2].down == 0);
        CHECK(!strcmp(pushed[3].key, "Left") &&
              pushed[3].down == 1);
        CHECK(!strcmp(pushed[4].key, "a") && pushed[4].down == 0);
        /* Present/close off the main thread touch nothing but
           isMainThread; present still drains the queue. */
        n3g_cocoa.cls_thread = (void*)"NSThread";
        n3g_cocoa.s_is_main = (void*)"isMainThread";
        n3g_cocoa.msg_send = (void*)stub_guard;
        n3g_gfx_queue(&g, 2, 0, 0, 0, 0, NULL, 0, 0);
        npushed = 0; sel_log[0] = 0;
        n3g_gfx_backend_present(&g, n3g_list());
        CHECK(npushed == 1 && !strcmp(pushed[0].kind, "close"));
        CHECK(!strcmp(sel_log, "isMainThread;"));
        g.ns_window = &sentinel_obj; sel_log[0] = 0;
        n3g_gfx_backend_close(&g);
        CHECK(g.ns_window == NULL && g.window == 0);
        CHECK(!strcmp(sel_log, "isMainThread;"));
    } else if (scenario == 6) {
        /* Present on the main thread: RGBA conversion, CGImage
           shape, layer contents, pump, close edge once, close. */
        N3Gfx* tg = &n3g_gfx_table[0];
        memset(tg, 0, sizeof(*tg));
        tg->w = 4; tg->h = 3;
        tg->rgb = (unsigned char*)calloc(4 * 3, 3);
        tg->rgb[0] = 10; tg->rgb[1] = 20; tg->rgb[2] = 30;
        tg->rgb[33] = 200; tg->rgb[34] = 210; tg->rgb[35] = 220;
        tg->window = 1; tg->cocoa_visible = 1;
        tg->ns_window = &sentinel_obj; tg->ns_view = &sentinel_obj;
        n3g_cocoa.msg_send = (void*)stub_present;
        n3g_cocoa.cls_thread = (void*)"NSThread";
        n3g_cocoa.cls_pool = (void*)"NSAutoreleasePool";
        n3g_cocoa.cls_date = (void*)"NSDate";
        n3g_cocoa.s_is_main = (void*)"isMainThread";
        n3g_cocoa.s_alloc = (void*)"alloc";
        n3g_cocoa.s_init = (void*)"init";
        n3g_cocoa.s_drain = (void*)"drain";
        n3g_cocoa.s_layer = (void*)"layer";
        n3g_cocoa.s_set_contents = (void*)"setContents:";
        n3g_cocoa.s_next_event =
            (void*)"nextEventMatchingMask:untilDate:inMode:dequeue:";
        n3g_cocoa.s_distant_past = (void*)"distantPast";
        n3g_cocoa.s_type = (void*)"type";
        n3g_cocoa.s_window = (void*)"window";
        n3g_cocoa.s_is_visible = (void*)"isVisible";
        n3g_cocoa.s_is_miniaturized = (void*)"isMiniaturized";
        n3g_cocoa.s_close = (void*)"close";
        n3g_cocoa.s_release = (void*)"release";
        n3g_cocoa.app = &sentinel_obj;
        n3g_cocoa.runloop_mode = &sentinel_obj;
        n3g_cocoa.colorspace = &sentinel_obj;
        n3g_cocoa.cg_provider = capture_provider;
        n3g_cocoa.cg_image = capture_image;
        n3g_cocoa.cg_release = count_release;
        n3g_cocoa.cg_provider_release = count_provider_release;
        n3g_gfx_backend_present(tg, n3g_list());
        CHECK(captured_size == 4 * 3 * 4);
        CHECK(captured_rgba[0] == 10 && captured_rgba[1] == 20 &&
              captured_rgba[2] == 30 && captured_rgba[3] == 255);
        CHECK(captured_rgba[44] == 200 &&
              captured_rgba[45] == 210 &&
              captured_rgba[46] == 220 &&
              captured_rgba[47] == 255);
        CHECK(img_w == 4 && img_h == 3 && img_bpc == 8 &&
              img_bpp == 32 && img_bpr == 16 &&
              img_info == (1u | (4u << 12)));
        CHECK(contents_image == &image_obj);
        CHECK(cg_release_calls == 1 && provider_calls == 1);
        CHECK(npushed == 0);
        visible_flag = 0;
        n3g_gfx_backend_present(tg, n3g_list());
        CHECK(npushed == 1 && !strcmp(pushed[0].kind, "close"));
        npushed = 0;
        n3g_gfx_backend_present(tg, n3g_list());
        CHECK(npushed == 0); /* close edge fires once */
        sel_log[0] = 0;
        n3g_gfx_backend_close(tg);
        CHECK(tg->ns_window == NULL && tg->window == 0);
        CHECK(strstr(sel_log, "close;") != NULL);
        CHECK(strstr(sel_log, "release;") != NULL);
        free(tg->rgb);
    } else {
        printf("unknown scenario %d\n", scenario);
        return 1;
    }
    printf("scenario %d ok\n", scenario);
    return 0;
}
"""

COCOA_CROSS_HARNESS = r"""
/* Darwin cross-compile harness: no SDK headers, just the
   declarations the pack needs, with the builtins referenced
   so the whole Cocoa branch is code-generated for the target
   ABI (NSRect/NSPoint struct passing included), not parsed. */
typedef unsigned long size_t;
typedef unsigned int uint32_t;
typedef unsigned long long uint64_t;
typedef unsigned long uintptr_t;
#define NULL ((void*)0)
#define SEEK_END 2
typedef struct FILE FILE;
void* malloc(size_t); void free(void*);
void* memset(void*, int, size_t);
void* memcpy(void*, const void*, size_t);
size_t strlen(const char*); int strcmp(const char*, const char*);
int snprintf(char*, size_t, const char*, ...);
int fprintf(FILE*, const char*, ...);
size_t fwrite(const void*, size_t, size_t, FILE*);
int fclose(FILE*); int fseek(FILE*, long, int); long ftell(FILE*);
double floor(double); int abs(int); char* getenv(const char*);
#define N3G_COLD static
enum { N3G_NIL, N3G_NUMBER, N3G_STRING, N3G_LIST, N3G_MAP,
       N3G_BOOL };
typedef struct N3GValue N3GValue;
typedef struct { size_t len; N3GValue* data; } N3GList;
struct N3GValue { int kind; union { double number;
    const char* str; N3GList* list; int boolean; } as; };
N3GValue n3g_map(void); N3GValue n3g_list(void);
N3GValue n3g_nil(void); N3GValue n3g_str(const char*);
N3GValue n3g_num(double); N3GValue n3g_bool(int);
void n3g_set(N3GValue, N3GValue, N3GValue);
void n3g_push(N3GValue, N3GValue);
N3GValue n3g_io_result(int, N3GValue, const char*);
const char* n3g_copy(const char*);
FILE* n3g_fopen(const char*, const char*);
void* n3g_native_open(const char*);
void* n3g_native_open_candidate(const char*);
void* n3g_native_sym(void*, const char*);
#include "nod3_pack_graphics.h"
int main(void) {
    void* refs[] = {(void*)n3g_try_gfx_open,
                    (void*)n3g_try_gfx_draw,
                    (void*)n3g_try_gfx_present,
                    (void*)n3g_try_gfx_save,
                    (void*)n3g_try_gfx_close,
                    (void*)n3g_try_gfx_clipboard};
    return refs[0] != NULL && refs[4] != NULL ? 0 : 1;
}
"""


def cocoa_stub_and_cross(builder: Builder):
    """Run the Cocoa branch against stub frameworks and
    cross-compile it to Mach-O. Local evidence for the
    fallback/present logic and the Darwin ABI; the real
    window remains the macOS CI probe below."""
    if os.name == "nt":
        skip("cocoa stub + cross", "gcc-style compiler not "
             "assumed on Windows")
        return
    cc = shutil.which("clang") or shutil.which("cc")
    if not cc:
        skip("cocoa stub + cross", "no C compiler")
        return
    stub = builder.tmp / "cocoa_stub.c"
    stub.write_text(COCOA_STUB_HARNESS)
    exe = builder.tmp / "cocoa_stub"
    p = subprocess.run(
        [cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
         "-Wno-unused-function", "-D__APPLE__",
         f"-I{ROOT / 'include'}", str(stub),
         "-o", str(exe), "-lm"],
        text=True, capture_output=True, timeout=300)
    check("cocoa stub harness compiles", p.returncode == 0,
          p.stderr)
    names = {0: "no loader refuses", 1: "no GUI session refuses",
             2: "not-on-console refuses",
             3: "sharedApplication failure refuses",
             4: "off-main refusal not cached",
             5: "event translation + off-main guards",
             6: "present blit + close edge"}
    for scenario, name in names.items():
        p = subprocess.run([str(exe), str(scenario)],
                           text=True, capture_output=True,
                           timeout=60)
        check(f"cocoa stub: {name}",
              p.returncode == 0 and
              f"scenario {scenario} ok" in p.stdout,
              p.stdout + p.stderr)
    clang = shutil.which("clang")
    if not clang:
        skip("cocoa darwin cross-compile", "clang not installed")
        return
    p = subprocess.run([clang, "-print-targets"], text=True,
                       capture_output=True, timeout=60)
    # -print-targets names the x86 backend "x86", not "x86_64".
    if "aarch64" not in p.stdout or "\n    x86 " not in p.stdout:
        skip("cocoa darwin cross-compile",
             "clang lacks arm64/x86_64 targets")
        return
    cross = builder.tmp / "cocoa_cross.c"
    cross.write_text(COCOA_CROSS_HARNESS)
    for target in ("arm64-apple-darwin", "x86_64-apple-darwin"):
        obj = builder.tmp / f"cocoa-{target}.o"
        p = subprocess.run(
            [clang, "-target", target, "-std=c11", "-Wall",
             "-Wextra", "-Werror", "-nostdinc", "-ffreestanding",
             "-D__APPLE__", f"-I{ROOT / 'include'}",
             "-c", str(cross), "-o", str(obj)],
            text=True, capture_output=True, timeout=300)
        magic = obj.read_bytes()[:4] if obj.exists() else b""
        check(f"cocoa branch cross-compiles {target} (Mach-O)",
              p.returncode == 0 and
              magic == b"\xcf\xfa\xed\xfe" and
              obj.stat().st_size > 10000,
              p.stderr)


def main():
    unit_source = ROOT / "tests/blocco_a_unit.n3"
    with tempfile.TemporaryDirectory() as td:
        tmp = pathlib.Path(td)
        builder = Builder(tmp)

        unit = builder.build(unit_source, "blocco_a_unit")
        p = builder.run(unit)
        print(p.stdout)
        check("gfx3d unit passes", p.returncode == 0 and
              "FAIL" not in p.stdout and
              "failures 0" in p.stdout, p.stderr)
        passes = [ln for ln in p.stdout.splitlines()
                  if ln.startswith("PASS ")]
        check("gfx3d assertion count", len(passes) >= 20,
              str(len(passes)))

        # The five native examples must at least type-check on
        # every platform (their runtime is platform-specific).
        for name in ("native_gl_glx", "native_gl_wgl",
                     "native_gl_cocoa", "native_audio_winmm",
                     "native_audio_cocoa", "native_audio"):
            p = subprocess.run(
                [sys.executable, str(ROOT / "tools/nod3.py"),
                 "check", str(ROOT / "examples/general" /
                              f"{name}.n3")],
                env=builder.env, text=True, capture_output=True,
                timeout=300)
            check(f"example {name} checks", p.returncode == 0,
                  p.stdout + p.stderr)

        branch_compiles(builder)
        cocoa_stub_and_cross(builder)

        window = builder.build_text(WINDOW, "blocco_a_window")
        # Forced headless fallback works everywhere.
        env = {**builder.env, "NOD3_GFX_HEADLESS": "1"}
        p = builder.run(window, "auto", env=env)
        check("NOD3_GFX_HEADLESS fallback",
              p.returncode == 0 and "backend headless" in p.stdout
              and "native_handle 0" in p.stdout,
              p.stdout + p.stderr)

        if sys.platform == "darwin":
            p = builder.run(window, "window")
            check("cocoa window opens",
                  p.returncode == 0 and
                  "backend cocoa" in p.stdout and
                  "native_handle 0" not in p.stdout and
                  "frames 5 close true" in p.stdout,
                  p.stdout + p.stderr)
            gl = builder.build(
                ROOT / "examples/general/native_gl_cocoa.n3",
                "native_gl_cocoa")
            p = builder.run(gl)
            check("NSOpenGL pixels exact",
                  p.returncode == 0 and
                  "backend cocoa" in p.stdout and
                  "gl pixels red true blue true error 0"
                  in p.stdout, p.stdout + p.stderr)
            audio = builder.build(
                ROOT / "examples/general/native_audio_cocoa.n3",
                "native_audio_cocoa")
            p = builder.run(audio)
            check("NSSound plays synthesized wav",
                  p.returncode == 0 and "played true" in p.stdout,
                  p.stdout + p.stderr)
        elif os.name == "nt":
            p = builder.run(window, "window")
            check("win32 window opens",
                  p.returncode == 0 and
                  "backend win32" in p.stdout and
                  "native_handle 0" not in p.stdout and
                  "frames 5 close true" in p.stdout,
                  p.stdout + p.stderr)
            gl = builder.build(
                ROOT / "examples/general/native_gl_wgl.n3",
                "native_gl_wgl")
            p = builder.run(gl)
            check("WGL pixels exact or defined unavailable",
                  (p.returncode == 0 and
                   "gl pixels red true blue true error 0"
                   in p.stdout) or
                  (p.returncode == 2 and
                   "gl unavailable" in p.stdout),
                  p.stdout + p.stderr)
            audio = builder.build(
                ROOT / "examples/general/native_audio_winmm.n3",
                "native_audio_winmm")
            p = builder.run(audio)
            check("WinMM plays or defined no-device",
                  "devices" in p.stdout and
                  ((p.returncode == 0 and
                    "played true" in p.stdout) or
                   (p.returncode == 2 and
                    "played false" in p.stdout)),
                  p.stdout + p.stderr)
        else:
            env = {k: v for k, v in builder.env.items()
                   if k != "DISPLAY"}
            p = builder.run(window, "window", env=env)
            check("window without display is defined error",
                  p.returncode == 2 and
                  "open_error window_unavailable" in p.stdout,
                  p.stdout + p.stderr)
            if shutil.which("xvfb-run"):
                p = subprocess.run(
                    ["xvfb-run", "-a", str(window), "window"],
                    cwd=tmp, env=builder.env, text=True,
                    capture_output=True, timeout=300)
                check("x11 window under Xvfb",
                      p.returncode == 0 and
                      "backend x11" in p.stdout and
                      "native_handle 0" not in p.stdout,
                      p.stdout + p.stderr)
                gl = builder.build(
                    ROOT / "examples/general/native_gl_glx.n3",
                    "native_gl_glx")
                p = subprocess.run(
                    ["xvfb-run", "-a", str(gl)], cwd=tmp,
                    env=builder.env, text=True,
                    capture_output=True, timeout=300)
                check("GLX OpenGL pixels exact",
                      p.returncode == 0 and
                      "gl pixels red true blue true error 0"
                      in p.stdout, p.stdout + p.stderr)
            else:
                skip("x11 window + GLX", "xvfb-run not installed")
            audio = builder.build(
                ROOT / "examples/general/native_audio.n3",
                "native_audio")
            p = builder.run(audio, "null")
            check("ALSA null plays or defined unavailable",
                  (p.returncode == 0 and
                   "played 11025 frames on null" in p.stdout) or
                  (p.returncode == 2 and
                   ("audio device unavailable" in p.stdout or
                    "native_library_unavailable" in
                    (p.stdout + p.stderr))),
                  p.stdout + p.stderr)

    print(f"blocco_a: {CHECKS} checks, {SKIPS} skips, all ok")


if __name__ == "__main__":
    main()
