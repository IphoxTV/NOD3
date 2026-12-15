# Graphics (M14 Blocco B): `std/graphics.n3` + graphics pack

Software rendering we own, a real window when the platform offers
one cheaply, and headless output you can assert on. No SDL, no
vendored renderer, nothing linked at build time.

```nod3
import "std/graphics.n3";
capabilities graphics, file_write ".";
fn main() -> int {
    let opened: map = gfx_open(640, 480, "Game", "auto");
    let handle: int = opened["value"]["handle"];
    gfx_draw(handle, list(list("clear", 16, 24, 16),
                          list("rect", 20, 20, 100, 50, 255, 0, 0),
                          list("text", 12, 10, 2, 255, 255, 255,
                               "SCORE 42")));
    let presented: map = gfx_present(handle);
    print(presented["value"]["hash"]);   // deterministic frame hash
    try_gfx_save(handle, "frame.png", "png");
    gfx_close(handle);
    return 0;
}
```

## Surface

- `gfx_open(w, h, title, mode) -> map`: w 16..1920, h 16..1080,
  at most 1920x1080 pixels, at most 4 open handles. Mode is
  `"headless"`, `"window"` or `"auto"`. Value
  `{handle, width, height, window, backend, native_handle,
  native_aux}` where backend is `"win32"`, `"cocoa"`, `"x11"`
  or `"headless"`. `native_handle`/`native_aux` are trusted
  interop handles for typed native declarations against the
  real window (HWND; NSWindow + content NSView; X11 Window +
  Display*; 0 headless) -- the pack still owns the lifetime. Errors: `invalid_size`, `invalid_title`,
  `invalid_mode`, `too_many_windows`, `window_unavailable`,
  `out_of_memory`.
- `gfx_draw(handle, commands) -> map`: one batch of at most 10000
  commands, validated whole before any pixel changes (a bad batch
  draws nothing, error `invalid_command`):
  `["clear",r,g,b]`, `["rect",x,y,w,h,r,g,b]`,
  `["box",x,y,w,h,thickness,r,g,b]`,
  `["line",x1,y1,x2,y2,thickness,r,g,b]`,
  `["circle",cx,cy,radius,filled,r,g,b]`, `["pixel",x,y,r,g,b]`,
  `["rrect",x,y,w,h,radius,r,g,b]` (filled rounded rect, corners
  anti-aliased by signed-distance coverage, radius clamps to
  `min(w,h)/2`, radius 0 is exactly `rect`),
  `["rbox",x,y,w,h,radius,thickness,r,g,b]` (rounded border ring
  inside the same shape, anti-aliased on both edges; UI borders,
  focus and hover rings use it so no square corner sticks out
  over a rounded fill),
  `["text",x,y,scale,r,g,b,"TEXT"]` (own 3x5 bitmap font, uppercase
  folded, scale 1..16, at most 256 chars; unchanged, so old frame
  hashes hold), `["ptext",x,y,size,r,g,b,"Text"]` (proportional
  anti-aliased font, below). Everything is clipped to
  the framebuffer; coordinates may be off-screen.
- `ptext`: glyphs are signed distance fields derived from
  Liberation Sans Regular (SIL OFL 1.1, attribution in the
  generated header), rendered once at 28px em by
  `tools/gen_gfx_font.py` (Pillow; reproducible, `--check`
  verifies the committed header), quantized to 4 bits over
  ±2.5 master px, nibble-packed + Ascii85 (152 glyphs, 28267
  packed bytes in `include/nod3_font_ptext.h`, no runtime font
  file, nothing linked). The renderer samples the SDF bilinearly
  and alpha-blends. `size` 9..28 is the nominal body height (em)
  in px; `y` is the top of the ascender box, ascender+descender
  is 32/28·size (size+2 at 14, size+4 at 28), the pen starts at
  `x`. True lowercase; printable ASCII plus
  `àèéìòùçñü¡¿€£°·—–‘’“”…` and common European/UI glyphs
  (`ÀÈÉÌÒÙÄËÏÖÜäëïöâêîôûß«»•©®™←→↑↓×÷±§`), decoded from UTF-8;
  unknown/invalid codepoints render as `?`, tab is four spaces,
  CR/LF zero width, at most 1024 bytes. Advances at size 14:
  space 3.9, `i/l/j` 3.1, `.` 3.9, `m` 11.7, `w` 10.1, capitals
  ~9–10, digits 7.8, average ~7; they scale linearly.
  `gfx_text_width(text,size) -> int` in `std/graphics.n3` is the
  exact width (per-glyph `floor(adv·size/4)` in 1/256 px, adv in
  1/1024 em, rounded up) — layout code should measure with it,
  not with the approximations.
- `gfx_present(handle) -> map`: value `{frame, hash, width, height,
  window, events}`. `hash` is a word-wise FNV-1a over the RGB framebuffer as
  16 hex digits (blocco 7: 8 bytes per step, little-endian
  assembly; values differ from the old byte-wise definition):
  the same scene hashes identically on every machine,
  which is what makes headless games testable. Window events are
  `{kind:"key",key,down}` (key is the typed character or `Left`,
  `Right`, `Up`, `Down`, `Escape`, `Return`, `space`),
  `{kind:"mouse",x,y,button,down}` (motion is button 0, down
  false), `{kind:"wheel",x,y,delta}` and `{kind:"close"}`;
  named keys include `Tab`,
  `BackSpace`, `Delete`, `Home`, `End`, `PageUp`, `PageDown`.
  Every key/mouse/wheel event also carries bool `shift`, `ctrl`,
  `alt`, `meta` (meta is Command on Cocoa, Super/Win elsewhere);
  Ctrl+letter reports the letter with `ctrl` true. Wheel `delta`
  is positive = scroll down (coherent with `dk_event`), 1.0 per
  notch: X11 buttons 4/5, Win32 `WM_MOUSEWHEEL`/120, Cocoa
  `scrollWheel` with the `deltaY` sign flipped (precise/trackpad
  deltas scaled by 1/16). Headless events are always empty:
  headless input is scripted by the app.
- `gfx_clipboard_get(handle)` / `gfx_clipboard_set(handle,text)`
  (builtin `try_gfx_clipboard(handle,"get"|"set",text)`, the
  100th builtin): the real OS clipboard through the window
  backend — Win32 `CF_UNICODETEXT`, Cocoa `NSPasteboard`, X11
  `CLIPBOARD` selection (ownership + `SelectionRequest` served
  from the present loop, `TARGETS`/`UTF8_STRING`/`STRING`;
  get converts `UTF8_STRING` with a bounded 500 ms wait that
  keeps pumping input; INCR huge transfers are not supported).
  X11 clipboard text dies with the window, standard selection
  semantics. Headless, an empty/non-text clipboard and a failed
  conversion are the defined error `clipboard_unavailable` —
  never a faked empty success. Set text over 32768 bytes is
  `clipboard_too_large`; a bad op is `invalid_op`. Needs the
  `graphics` capability like the other `try_gfx_*`.
- `try_gfx_save(handle, path, "png"|"ppm") -> map`: builtin used
  directly (no std wrapper, so importing `std/graphics.n3` does not
  force `file_write` on window-only programs). PNG is our own
  encoder (stored zlib blocks, own CRC32/Adler32): files are larger
  than compressed PNG, valid everywhere. PPM is binary P6. Value is
  bytes written; errors `invalid_format`, `invalid_path`,
  `open_failed`, `write_failed`, `capability_denied`.
- `gfx_close(handle) -> map`: double close / forged handle is
  `invalid_handle` (generation-tagged handles).
- `gfx_run(handle, on_frame, fps, max_frames) -> map`:
  `on_frame(frame, events)` returns a command list or `nil` to stop;
  pacing by `sleep_ms`. Value `{frames, last_hash, closed}`.
- `std/graphics_event.n3` `gfx_event_run(...)`: same contract, but
  each frame is a `std/event.n3` timer (input through the Blocco A
  event loop). That module also needs `network` declared, only
  because `event.n3` contains `try_poll`; no socket is opened.

## Capability and targets

`capabilities graphics;` is mandatory: like `native`, legacy full
access does **not** cover graphics, because opening a window is an
outward act. `try_gfx_save` additionally needs `file_write`, and its
path obeys the declared write roots. The pack header
(`include/nod3_pack_graphics.h`) is included only when a program uses
a `try_gfx_*` builtin; other programs compile the pre-pack runtime.
General C11 only: PE64 IR79 rejects the six builtins at compile
time (declared divergence, `TARGETS.md`).

Window backends: on Linux the system `libX11` is loaded at runtime
by base name through the native pack loader (never linked, no
headers needed, no SDL); on Windows a native Win32 backend
(`CreateWindowExW`, `StretchDIBits` blit of the same framebuffer,
`WM_*` events queued into the same event maps) is compiled in only
under `_WIN32`, linking user32/gdi32 by MSVC pragma (MinGW: add
`-luser32 -lgdi32`); on macOS a Cocoa backend (blocco A, below).
`"window"` without a backend/display is the defined error
`window_unavailable`; `"auto"` falls back to headless and says so
in `backend`; `NOD3_GFX_HEADLESS=1` forces the fallback on every
platform. On macOS "without a display" includes a session with
no GUI / not on the console and opening from a non-main thread
(Cocoa section below).

Limits, honestly: no GPU in the pack itself (OpenGL is reached
through typed native declarations, blocco A below), no image
loading, no vsync, one embedded font weight (Liberation Sans
regular; the 3x5 `text` remains for HUDs), RGB24 only, fixed-size
native window, no IME/composition (keys arrive as finished
events), clipboard text only (no images/files).

## Evidence and measured advantage

`tests/m14_blocco_b_integration.py` (headless determinism, atomic
validation, PNG/PPM bytes, capability compile errors, declared
fallback, real X11 window under Xvfb, `examples/general/snake.n3`
deterministic headless + window). `bench/m14_blocco_b_bench.py`,
600 frames of a 640x480 scene (clear + 120 rects + 40 circles + 20
lines + text + hash), median of 3, local Linux 2026-12-12:

| | time | fps | executable | source |
|---|---|---|---|---|
| NOD3 graphics pack | 1.61 s | 373 | 98 KB | 40 lines |
| Python pure bytearray framebuffer | 26.7 s | 22 | interpreter + script | 32 lines |

pygame is not installed in this environment and installing it is the
dependency this design refuses; the Python arm is therefore the
honest no-dependency comparison, and it is ~16x slower. The real
advantage is not just fps: one small executable, a declared
capability, and a frame hash that makes rendering regression-testable
headless — none of which the Python script gives you.

## UI-as-data, input, audio, a real game (SUPERARE blocco 7)

- `std/ui.n3`: a screen is node data (`ui_node/ui_color/ui_label`);
  `ui_layout_row/col/grid` assign positions (padding/gap, pure);
  `ui_render`/`ui_render_focus` lower to draw commands (focus
  ring); `ui_hit` hit-tests; `ui_input_new`/`ui_input_event` fold
  graphics-pack key/mouse/close events into
  `{focus,pressed,clicked,closed}` state (Tab/arrows move focus,
  Return/space press, mouse clicks and focuses). No imports, so
  UI data drags no file capability into a graphics program.
- `std/audio.n3`: own synthesis, no samples/device: `audio_tone`
  (sine/square/triangle/seeded-noise, exponential decay envelope)
  to PCM16 bytes, `audio_mix`, `audio_wav`/`audio_save_wav`
  (RIFF/WAVE). Deterministic bytes on every machine. Playback on
  a real device goes through typed native declarations (FFI front,
  below); synthesis and the file format are ours.
- `examples/general/breakout.n3`: complete playable game (paddle/
  ball/40 bricks/lives/levels/score, HUD via UI layout, beeps via
  audio synthesis, PNG+WAV out). Headless deterministic autopilot
  (assertable score/hash), window mode with keyboard/mouse under
  X11, `fps 0` unpaced bench loop.
- Pack speed (blocco 7): rect/clear fill by memcpy pattern
  doubling + row memcpy (same pixels), frame hash word-wise.
  Measured (`bench/superare/blocco68_bench.py game`, 3600 frames
  640x480 headless, median of 3): NOD3 **2532 fps**, exe 174 KB;
  Python equivalent (same physics/autopilot, bytearray slice-fill
  rendering, no text glyphs and hash only at the end — both favor
  Python) 642 fps. Same final score/lives/bricks/beeps in both
  arms. X11 window verified under Xvfb (`backend x11`, 120 frames
  at 60 fps). pygame is not installed here; installing it is the
  dependency this design refuses.

## Refinements (SUPERARE2 blocco 6)

- UI: nodes may carry `"disabled": true` (`ui_set_disabled`):
  rendered dimmed, skipped by focus traversal and hit-testing
  (clicks/hover pass over them). Input state gains `"hover"`
  (id under the mouse, updated on move and down events);
  Home/End jump to first/last focusable. `ui_layout_wrap`
  flows nodes left-to-right wrapping past a max width and
  returns `{w,h,lines}`. `ui_render_state(nodes,bg,focus,hover)`
  lowers disabled/hover/focus in one pass.
- Audio: `audio_stats` (frames/peak/RMS), `audio_gain`
  (clamped), `audio_concat` over PCM16 byte lists make the
  synthesis verifiable without a device (the integration test
  decodes the WAV with Python `wave`, checks peak and the
  440 Hz zero-crossing rate). Playback (FFI front): the ALSA PCM
  API is pointer-based (`snd_pcm_open(&handle,...)`,
  `snd_pcm_writei(handle,buf,frames)`) and is now declared
  honestly with the `handle`/`bytes`/`out handle`/`i32` native
  types (docs/native.md) — no audio pack, no new builtin.
  `examples/general/native_audio.n3` synthesizes a tone with
  `std/audio.n3` and plays it: on this machine (no `/dev/snd`)
  the ALSA `null` plugin device accepts real frames
  (`played 11025 frames on null drain 0 close 0`), an absent
  device is a defined error with the ALSA code, exit 2, and the
  declarations verify against `/usr/include/alsa/pcm.h` with
  `tools/nod3ffi.py --check`. Windows/macOS playback is declared
  the same way in `examples/general/native_audio_winmm.n3`
  (WinMM `PlaySoundA`, `SND_NODEFAULT` so no device is a defined
  false) and `native_audio_cocoa.n3` (AppKit `NSSound` through
  the objc runtime; CoreAudio's AudioQueue needs a C callback
  the FFI cannot declare). Synthesis + WAV remain the portable
  path.
- `examples/general/dashboard.n3`: the serious combined
  example — 200k string-labelled rows dictionary-encoded and
  aggregated, UI-as-data bars with wrap layout and scripted
  Tab/hover/click input, headless frame hash, synthesized
  tone measured and saved. Deterministic output.

## Sistema GUI: real widgets, software 3D, audio tools

`examples/general/gui_demo.n3` is the combined proof: widgets,
a rotating teapot, synthesized/mixed/decoded audio, deterministic
headless hash; `window`/`auto` opens the native window and the
same widgets answer real input. Evidence:
`tests/sistema_gui_integration.py` (61 in-program assertions +
Python `wave` oracle + X11 under Xvfb + Win32-branch compile),
bench `bench/sistema_gui/bench.py` -> `results.json`.

### Widgets (`std/ui.n3`)

Checkbox, grouped radio, slider (click + drag), textinput
(keyboard edit: printable keys, BackSpace/Delete, cursor keys,
Return submits), listbox (scroll offset follows selection),
scrollbar (vertical/horizontal by shape, track paging + thumb
drag), progress, menu dropdown, tabs — still node data, lowered
by `ui_render`/`ui_render_state` to the existing draw commands,
folded by `ui_input_event` with the same hit/focus/disabled
rules as buttons (progress never takes focus; an open menu's
dropdown is part of its hit area; disabled widgets are dimmed
and transparent to input). Constructors
(`ui_checkbox`, `ui_radio`, `ui_slider`, `ui_textinput`,
`ui_listbox`, `ui_scrollbar`, `ui_progress`, `ui_menu`,
`ui_tabs`) return result maps with defined errors
(`invalid_widget_id`, `invalid_widget_geometry`,
`invalid_slider_range`, `invalid_scrollbar_range`,
`invalid_items`, `invalid_selection`, `invalid_textinput`);
values clamp, selection indices do not. A node mutated into an
invalid state fails the whole render with
`invalid_widget:<id>:<reason>`. Input state gains `changed`,
`submitted` and `dragging`. A focused widget consumes its own
keys (arrows adjust a slider/listbox/tabs/radio, printable keys
edit a textinput); Tab always traverses, so no widget traps the
keyboard. Old node kinds keep their exact previous behavior.
Setters `ui_set_value`/`ui_set_checked`/`ui_select`/`ui_set_text`
and `ui_widget_value`/`ui_find` complete the surface.

### Native window (Win32)

The pack's `_WIN32` branch is conservative C11 for MSVC (no GNU
extensions): window class + `CreateWindowExW` at framebuffer
size, UTF-8 title converted with the runtime's wide helper,
`StretchDIBits` top-down BGRA blit each present, `WM_CLOSE`
queued as a `close` event (the app decides when to
`gfx_close`), mouse buttons 1/2/3 = left/middle/right, motion as
button 0. Printable keys arrive via `WM_CHAR` (down only, ASCII,
space reported as `"space"` to match X11); named keys arrive as
down/up pairs. Boundary, honestly: this branch is compile-proven
here only against a faithful stub SDK (`clang -Wall -Wextra
-Werror`, in the integration test) — mingw is not installed in
this environment and no real Windows run has happened yet; the
MSVC CI compile and a first real-Windows run are the remaining
proof. X11 gained PointerMotion events and the named keys above
(real window verified under Xvfb).

### Software 3D (`std/gfx3d.n3`)

Our own rasterizer in pure NOD3 — no GPU, no new pack builtin:
vectors/matrices (row-major, `g3_perspective`, `g3_look_at`,
rotations), meshes as data (`g3_cube`, `g3_pyramid`,
`g3_sphere`, `g3_lathe`, `g3_cone`, `g3_tube`, `g3_merge`,
`g3_teapot_simple`: lathe body + cone spout + tube handle, a
declared simplification, not the Utah dataset), and
`g3_render(mesh, model, view_proj, ox, oy, w, h, light, bg,
cull)` returning existing 2D commands: one `rect` span per
horizontal run of equal color, from a per-pixel z-buffer and
color buffer held in flat lists, flat shading from the
model-space normal. `gfx_draw_chunked` (std/graphics.n3) draws
command lists over the 10000-batch limit. Since blocco A the
rasterizer clips in homogeneous clip space against all six
frustum planes and renders textures (next section). Declared
boundaries: no per-vertex shading, no mipmaps, viewport at most
640x480, at most 4000 faces. The shaded branch also exists as
the internal primitive `__raster_shaded` (General and
freestanding runtimes, no new public builtin): an exact C
replica of `g3_render_core`'s shaded path over flat
vertex/face/color buffers and a precomposed mvp, returning
`[commands, drawn, spans, pixels, clipped]` or
`[nil, error_name, 0, 0, 0]` (`invalid_*` / `too_many_spans`),
with identical commands and hash on the same scene
(`tests/raster_shaded_integration.py` differentially pins
this, including clipping, culling and mirrored winding).
PE64 IR79 has no native blob for it and refuses it at compile
time by name (TARGETS.md); the pure-NOD3 path above remains
the PE64 route. Measured (`bench/sistema_gui/results.json`, median of
3, shared VM so absolute fps varies; identical algorithm/mesh
in both arms, command hashes equal): cube 320x240 NOD3
**64 fps** vs pure Python 51 fps (1.28x); teapot (632 faces)
NOD3 **41 fps** vs Python 22 fps (1.85x). Widget render+input:
~7.2k iterations/s for 7 widgets (44 commands/frame).

### Audio tools (`std/audio.n3`)

Everything before the device is ours: `audio_decode_wav`
(RIFF/WAVE PCM 8/16/24-bit, mono/stereo downmixed to mono
PCM16, unknown chunks skipped, `unsupported_wav_format` for
float/compressed — never a silent misread), `audio_resample`
(linear, any 4000..192000), ADSR (`audio_tone_adsr`,
`audio_envelope_adsr`), sawtooth/pulse oscillators and
`audio_chirp`, multi-channel mixer with gain/pan
(`audio_mix_channels`, `audio_mix_stereo` +
`audio_wav_stereo`), `audio_fade`/`audio_trim`/
`audio_reverse`/`audio_normalize`. Measured: decode 1 s stereo
+ resample 22050->44100 in ~60 ms per iteration (median of 3
runs of 20). Playback on a real device is the FFI-front example
above (examples/general/native_audio.n3); no draw-command hack
was used to fake it.

## Blocco A: Cocoa window, clipping + textures, OpenGL, system audio

### Cocoa window (macOS)

The pack's `__APPLE__` branch is a real NSWindow driven from
C11: AppKit/CoreGraphics/libobjc are dlopened by absolute
framework path through the native pack loader (never linked, no
Objective-C compilation, no SDK headers) and every message goes
through `objc_msgSend` cast to its exact typed signature, so
`NSRect`/`NSPoint` follow the platform ABI on arm64 and x86_64.
Each present converts the framebuffer to RGBA, wraps it in a
`CGImage` (the data provider owns the copy) and sets it as the
content view layer's contents; events are polled non-blockingly
from `NSApplication` (`nextEventMatchingMask:` with
`distantPast`), translated into the same event maps as
X11/Win32 (named keys by keyCode, printable ASCII, mouse
buttons 1/2/3, motion button 0), mouse events are re-sent to
AppKit so the titlebar works, key events are consumed, and the
close button is the `isVisible` edge (`releasedWhenClosed` is
NO). No `[NSApp run]`: the frame loop owns pacing. A session
without a GUI is refused up front
(`CGSessionCopyCurrentDictionary` NULL, or
`kCGSessionOnConsoleKey` explicitly false -- plain SSH, or SSH
while another user holds the GUI) so `"auto"` falls back
instead of aborting inside AppKit; if the session probe itself
is missing the backend refuses rather than guessing. The app
is activated with `-[NSApplication activate]` where it exists
(macOS 14+), `activateIgnoringOtherApps:` before that. Mouse
coordinates are framebuffer pixels with (0,0) at the top-left,
like X11/Win32.
Boundaries: fixed-size window in points (Retina scales the
layer), ASCII printable keys, modifier-only presses are not
reported (modifiers ride on key/mouse/wheel events, meta =
Command; `scrollWheel` and `NSPasteboard` clipboard included),
one NSApplication per process. AppKit is main-thread only, and
the pack enforces
it: opening from another thread is the defined
`window_unavailable` (so `"auto"` falls back to headless and
says so in `backend`), that refusal is not cached -- a later
open on the main thread can still succeed -- presenting from
another thread skips the blit and the event pump and only
drains already-queued events (the frame hash is unaffected),
and closing from another thread leaks the NSWindow rather
than touching AppKit off-thread; close on the thread that
opened the window. With the thread pack the `try_gfx_*` builtins
are main-thread-confined like the other packs
(`thread_unsafe_builtin` inside a worker, docs/thread.md), so
these backend guards are defense in depth behind that.
Evidence: all four backend branches compile `-Werror` against
stub SDKs locally, the Cocoa branch runs against a stub
objc/AppKit/CoreGraphics runtime (loader/session/on-console/
off-main refusals with NSApplication never touched, event
translation incl. the top-left mouse origin, present RGBA
blit shape, close edge firing once), and it cross-compiles
to arm64 and x86_64 Mach-O objects with the builtins
referenced so the whole branch is code-generated for the
Darwin ABI (`tests/blocco_a_integration.py`, 27 checks
locally on Linux). The real window is asserted by that test
on the macOS CI job (which is non-blocking for runner
scarcity, so the result is visible evidence either way). It
has not run on a physical Mac here -- declared, not claimed.

### 3D clipping and textures (`std/gfx3d.n3`)

Triangles are clipped Sutherland-Hodgman style in homogeneous
clip space against all six planes (`-w <= x/y/z <= w`), with
uv interpolated in clip space; a triangle crossing the near
plane is cut, not dropped, and `clipped` in the result counts
faces the clipper touched. Fully-inside triangles take the
exact previous path: flat cube/teapot command hashes are
anchored in the test and unchanged. Textures are data:
`g3_texture(w,h,pixels)` / `g3_texture_ex(...,filter,wrap)`
(packed `0xRRGGBB`, at most 256x256, nearest/bilinear,
repeat/clamp, v=1 is the top row), vertices may carry uv
(`list(x,y,z,u,v)`, `g3_mesh_uv`, `g3_set_uvs`; lathe/tube/
sphere/cone carry uvs with a duplicated seam vertex,
`g3_cube_textured` maps each face 0..1), and
`g3_render_ex(...,texture)` interpolates uv
perspective-correctly (u/w, v/w, 1/w), tinting the texel by
face color and flat shade. `g3_sample_texture` is the pure
sampler. Boundaries: no mipmaps/anisotropy (minification
aliases), no alpha, no per-vertex shading. Measured numbers:
`bench/blocco_a/REPORT.md`.

### OpenGL through the FFI (no GPU pack)

`examples/general/native_gl_glx.n3` (Linux, proven here under
Xvfb: Mesa llvmpipe renderer string printed as-is, exact
`glReadPixels`+`memcmp` pixel proof), `native_gl_wgl.n3`
(Windows: WGL against the pack window's `native_handle`), and
`native_gl_cocoa.n3` (macOS: `NSOpenGLContext` on the pack
view's `native_aux`, OpenGL framework resolved by name through
the loader; Apple-deprecated, legacy profile). Immediate-mode
GL 1.1 calls are what every platform still accepts through
declared `handle`/`bytes`/`i32`/`f32` signatures; shader
programs are not reachable honestly today (`glShaderSource`
wants `char**`, and there is no out-bytes type), and a hardware
GPU is never claimed -- the renderer string is the evidence.

### System audio paths

ALSA (Linux, `native_audio.n3`), WinMM `PlaySoundA` (Windows,
`native_audio_winmm.n3`: device count printed, no device is a
defined false/exit 2), NSSound (macOS,
`native_audio_cocoa.n3`: duration read back, play/isPlaying
checked). All three synthesize with `std/audio.n3` and play
through declared native signatures; `tests/blocco_a_integration.py`
runs the platform's path in CI.

## Blocco B: clipping/texture hardening, declared-pack stub proof

Blocco A landed the surfaces above; blocco B hardened them and
proved the declared Windows/macOS paths as far as a Linux host
honestly can.

### 3D fixes (`std/gfx3d.n3`, `tests/blocco_b_unit.n3`, 19 assertions)

- Cull/degenerate now use the signed area of the **whole**
  clipped polygon. The first three vertices are not enough:
  clipping a triangle with a vertex exactly on a frustum
  corner emits duplicate leading vertices, whose first-three
  area is zero for a plainly visible polygon — it was dropped
  (regression scene in the unit test; the reversed winding is
  still culled).
- Only `cw <= 0` is degenerate. The old absolute `1e-7`
  epsilon silently dropped scenes whose near plane is tinier
  than that; a `near=1e-8` scene now renders.
- Textures are shape-validated at render in O(1)
  (`g3_texture_shape_valid`: keys, types, dims, filter/wrap,
  pixel count); the constructor still validates every pixel
  (`g3_texture_valid`). A forged map with a bogus filter/wrap
  or wrong-typed fields is `invalid_texture` — before, a
  wrong-typed `w` crashed the render with a runtime type
  error instead of the defined error. Forged pixel values
  are clamped by the rasterizer/sampler, never a channel
  above 255. Rescanning all pixels per frame was measured
  first and rejected: ~10 ms/frame of pure validation at
  256x256 (`bench/blocco_b/REPORT.md`).
- Validated values are copied at construction (mesh faces,
  texture pixels): mutating the caller's lists afterwards
  cannot smuggle an unvalidated index/color/pixel into the
  rasterizer.
- Coverage added: every frustum plane cuts rather than drops
  (right/top/bottom/far/near; left was blocco A), beyond-far
  is a defined empty, the near-plane cut of a textured
  triangle carries interpolated uv (both texels present, cut
  vertices inside, uv exact at the cut), bilinear repeat
  blends across the seam, camera-inside textured cube fills
  the viewport with all 12 faces clipped.

Boundaries unchanged: no mipmaps/anisotropy, no alpha, no
per-vertex shading, viewport ≤640x480, ≤4000 faces, texture
≤256x256, and per-render texture shape validation is O(1)
(measured in `bench/blocco_b/REPORT.md`).

### Windows/macOS declared paths: stub proof, not runtime proof

`tests/blocco_b_stub_integration.py` executes the four
declared examples (`native_audio_winmm`, `native_audio_cocoa`,
`native_gl_wgl`, `native_gl_cocoa`) on Linux against stub
shared libraries (`libwinmm`/`libobjc`/`libuser32`/`libgdi32`/
`libopengl32`/`libOpenGL` on `LD_LIBRARY_PATH`) that record
every call and argument. It asserts, among others: WinMM
flags `131074` (SND_FILENAME|SND_NODEFAULT) with a real RIFF
WAV on disk; the NSSound selector sequence with
`byReference=0`, duration read back, play/isPlaying/stop; the
WGL `PIXELFORMATDESCRIPTOR` bytes (nSize 40, dwFlags 37,
cColorBits 32, cDepthBits 24) and GetDC→Choose→Set→
wglCreateContext→wglMakeCurrent order; the NSOpenGL attribute
array `5 8 32 12 24 0`, setView/makeCurrentContext/
flushBuffer; exact-pixel `glReadPixels` memcmp in both GL
paths; and the defined exit-2 failure modes (no audio device,
NSSound init failure, no pixel format, no GL context) via
stub failure switches. The stub renderer string is
`stub-not-a-gpu`, printed as-is.

What this proves is the NOD3 side: declaration signatures,
argument marshaling, call sequence, and error handling. It
does **not** prove WinMM/NSSound/WGL/NSOpenGL themselves —
that remains the blocco A test on the Windows/macOS CI jobs
(macOS non-blocking). No GPU pack was added: OpenGL stays
FFI-declared immediate-mode, shader `char**` stays
unreachable, and WASAPI/CoreAudio-callback stay outside the
declared signatures. The objc stub's `objc_msgSend`
trampoline is x86-64 assembly (one symbol returning pointer,
BOOL and double); other architectures skip the stub layer
and still run the unit layer.
