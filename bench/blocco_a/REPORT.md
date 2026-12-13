# Blocco A (2026-12-13) — GUI/3D/audio, measured with boundaries

Scope: macOS Cocoa real window (or proven boundary), 3D
near-plane clipping + texture, GPU/OpenGL via FFI handle where
possible with the software path complete, Windows/macOS system
audio/GUI paths provable in CI. No GitHub upload (coordinator),
no license change.

## What landed

- **Cocoa window** (`include/nod3_pack_graphics.h`, `__APPLE__`
  branch): real NSWindow from C11 — AppKit/CoreGraphics/libobjc
  dlopened by framework path, `objc_msgSend` with typed casts,
  CGImage blit into the content view layer, non-blocking event
  pump into the same event maps as X11/Win32, close-button edge
  detection, no-GUI-session refusal before touching
  NSApplication (`window_unavailable`, so `auto` falls back).
  `gfx_open` also returns `native_handle`/`native_aux` (HWND;
  NSWindow+NSView; X11 Window+Display*) for FFI interop, and
  `NOD3_GFX_HEADLESS=1` forces the fallback everywhere.
- **3D clipping + texture** (`std/gfx3d.n3`): Sutherland-Hodgman
  in homogeneous clip space against all six planes (near plane
  cuts instead of dropping; `clipped` counts touched faces;
  fully-inside flat scenes hash-identical to before, anchored
  in the test). Textures as data (`g3_texture[_ex]`,
  nearest/bilinear, repeat/clamp, ≤256×256), per-vertex uv
  (lathe/tube/sphere/cone with duplicated seam,
  `g3_cube_textured`), perspective-correct interpolation in
  `g3_render_ex`, pure sampler `g3_sample_texture`.
- **OpenGL via FFI** (no GPU pack, no new builtin):
  `native_gl_glx.n3` / `native_gl_wgl.n3` /
  `native_gl_cocoa.n3` — context creation + immediate-mode
  triangle + `glReadPixels`/`memcmp` exact-pixel proof.
  Native loader resolves Apple framework names
  (`"OpenGL"`, `"AppKit"`) for declarations.
- **System audio**: `native_audio.n3` (ALSA),
  `native_audio_winmm.n3` (WinMM PlaySound, defined no-device),
  `native_audio_cocoa.n3` (NSSound via objc runtime).
- **CI**: `tests/blocco_a_integration.py` wired into
  `.github/workflows/ci.yml` on Linux GCC/Clang, macOS Clang
  (job already non-blocking) and Windows MSVC, with
  per-platform expectations inside the test.

## Measured (local Linux, shared VM under parallel load)

`python3 bench/blocco_a/bench.py` → `results.json`, medians of
3, 320×240. Load average during the run was 6–15 (other blocks
in parallel), so absolute fps is depressed and small ratios
are noise — teapot textured "beating" flat is load, not speed.
Deterministic columns (pixels/hash/clipped) are exact.

| scene | fps med | ms/frame | pixels | clipped |
|---|---|---|---|---|
| cube flat | 26 | 38.3 | 7515 | 0 |
| cube textured nearest | 20 | 47.6 | 6826 | 0 |
| cube textured bilinear | 13 | 73.2 | 6826 | 0 |
| teapot flat (632 faces) | 12 | 81.2 | 2761 | 0 |
| teapot textured | 14 | 67.8 | 2761 | 0 |
| camera inside textured cube | 3 | 274.5 | 76800 | 12/12 |

Reading, honestly: nearest texture costs roughly +25% over
flat on the cube in this run, bilinear roughly +90% over flat;
the clipped-inside scene is a full-screen textured fill whose
span list is the bottleneck (pure-NOD3 rasterizer, declared).
Earlier quieter sistema numbers (teapot 41 fps) remain the
better absolute reference; this bench's value is the
flat/textured/clipped comparison and the hash anchors.

Local proof runs (2026-12-13): `tests/blocco_a_integration.py`
17 checks 0 skips (gfx3d unit 24 assertions, all four window
branches compile `-Werror` against stub SDKs, X11 window under
Xvfb, GLX exact pixels — Mesa 25.2.8 llvmpipe, GL 4.5
compatibility — ALSA null 11025 frames);
`tests/sistema_gui_integration.py` 18 checks;
`tests/m14_blocco_b_integration.py` 35 checks;
`tests/check_consistency.py` green after this report.

## Honest boundaries

- Cocoa/WGL/WinMM/NSOpenGL/NSSound have **not run here** (no
  Mac/Windows in this VM): branch-compile proof locally, real
  runtime proof is the CI run the coordinator triggers (macOS
  job non-blocking, so a failure is visible, not silent).
  NSOpenGL attaching to the pack's layer-backed view is the
  riskiest single call; if CI shows it failing, the fix is a
  dedicated NSOpenGLView, which needs struct-by-value FFI the
  language does not have — that would be a declared boundary,
  not a fake.
- OpenGL is immediate-mode GL 1.1 through declared signatures:
  shader programs need `char**` (`glShaderSource`) and there is
  no out-bytes FFI type, so modern GL is unreachable honestly
  today. Renderer strings are printed as-is (llvmpipe/GDI
  software on CI) — no hardware-GPU claim.
- Textures: no mipmaps/anisotropy (minification aliases), no
  alpha, no per-vertex shading; viewport ≤640×480, ≤4000
  faces, texture ≤256×256 (pure-NOD3 rasterizer ceilings).
- Cocoa: fixed-size window in points (Retina scales), ASCII
  printable keys, one NSApplication per process.
- Audio: WASAPI (COM vtables) and CoreAudio AudioQueue (C
  callback) are outside declared FFI signatures; WinMM/NSSound
  are the honest system paths. No device = defined error.
