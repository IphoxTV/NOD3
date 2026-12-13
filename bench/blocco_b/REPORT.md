# Blocco B (2026-12-13) — 3D hardening + declared-pack stub proof

Scope: 3D clipping near-plane + texture, GPU/OpenGL via
FFI/declared pack, Windows/macOS audio declared pack with
stub tests. Blocco A had just landed the surfaces themselves
(6-plane clipping, textures, GLX/WGL/NSOpenGL examples,
ALSA/WinMM/NSSound examples) in the same working tree, so
blocco B did not duplicate them: it hardened the rasterizer,
proved the declared Win/mac paths against recording stubs,
and measured. No GitHub upload (coordinator), no license
change, no new builtin, no GPU pack.

## What landed

- **Whole-polygon cull area** (`std/gfx3d.n3`): clipping can
  emit duplicate leading vertices (vertex exactly on a
  frustum corner); first-three-vertex area was zero and a
  visible polygon was dropped. Regression scene in
  `tests/blocco_b_unit.n3` (drawn, 12800 px; reversed winding
  still culled). Verified failing on the pre-B code.
- **No absolute w epsilon**: only `cw <= 0` is degenerate;
  a `near=1e-8` scene that the old `1e-7` threshold dropped
  now renders (also verified failing pre-B).
- **Texture shape validation at render** (O(1)):
  forged filter/wrap/wrong-typed fields are
  `invalid_texture` (pre-B: wrong-typed `w` crashed the
  render). Constructor still validates every pixel; forged
  pixel values are clamped, never a channel >255. Full
  per-frame pixel rescan was implemented, measured
  (~10 ms/frame at 256x256, below), and rejected.
- **Copied validated values**: mesh faces and texture pixels
  are copied at construction; caller mutation afterwards
  cannot smuggle unvalidated indices/colors/pixels in.
- **Stub proof** (`tests/blocco_b_stub_integration.py`,
  13 checks, CI-wired Unix+Windows): the WinMM, NSSound,
  WGL and NSOpenGL examples executed on Linux against
  recording stub libraries — flags/selectors/PFD bytes/
  attribute arrays/call order asserted, exact-pixel memcmp,
  defined exit-2 failure modes via stub switches. This
  proves the NOD3 side (signatures, marshaling, sequence,
  error handling), **not** WinMM/NSSound/WGL/NSOpenGL
  themselves; that runtime proof remains blocco A on the
  Windows/macOS CI jobs (macOS non-blocking). Stub renderer
  string is `stub-not-a-gpu`.
- Unit coverage: all six planes cut (not drop), beyond-far
  defined empty, near-plane textured cut with interpolated
  uv (exact at the cut), bilinear repeat seam, camera-inside
  textured cube (12/12 clipped, full-viewport fill).

## Measured (local Linux, shared VM, medians of 3)

`python3 bench/blocco_b/bench.py` -> `results.json`.
Load average 1.1-5.2 during the run; hashes/pixels/clipped
are exact and stable across runs, fps is indicative.

| scene | fps med | ms/frame | pixels | clipped |
|---|---|---|---|---|
| cube textured nearest 320x240 | 118 | 8.4 | 6826 | 0 |
| near-plane crossing textured tri 160x160 | 51 | 19.3 | 25600 | 1 |
| camera inside textured cube 320x240 | 13 | 76.2 | 76800 | 12/12 |
| duplicate-clip-vertex polygon 160x160 | 526 | 1.8 | 12800 | 1 |
| 256x256 texture, 64x64 viewport | 1410 | 0.7 | 362 | 0 |

The last row is the validation-cost isolation: with the
first (rejected) design that rescanned every texture pixel
per render, the same scene measured 99 fps / 10.0 ms/frame
(load 2.9-5.8, so the ratio is indicative, the domination
is not: 362 rasterized pixels cannot cost 10 ms). O(1)
shape validation + constructor pixel validation + forged-
pixel clamping keeps the defined-error contract without
taxing honest textures. Command hashes are identical
before/after that change (e.g. cube_tex `1351650605`).

Local proof runs (2026-12-13): `tests/blocco_b_stub_integration.py`
13 checks 0 skips (unit 19 assertions + 12 stub checks);
pre-B code fails the unit on duplicate-clip-vertex,
tiny-near and forged-texture cases (one as a runtime crash).
Blocco A integration and consistency re-run after this
report; results in the coordinator handoff.

## Honest boundaries

- Stub proof is not OS runtime proof (above). Cocoa/WGL/
  WinMM/NSSound/NSOpenGL still have not run on a physical
  Mac/Windows here; CI is the evidence, macOS non-blocking.
- OpenGL stays FFI-declared immediate-mode GL 1.1: no GPU
  pack, shader `char**` unreachable, renderer string is the
  evidence, no hardware-GPU claim. WASAPI (COM) and
  CoreAudio AudioQueue (C callback) stay outside declared
  signatures; WinMM/NSSound are the honest audio paths.
- Software 3D ceilings unchanged: viewport ≤640x480,
  ≤4000 faces, texture ≤256x256, no mipmaps/anisotropy/
  alpha/per-vertex shading. Full-screen textured fill
  (camera-inside, 13 fps here) is the pure-NOD3 rasterizer's
  declared bottleneck; the honest next step remains a pack
  triangle command, which needs a frontend builtin.
- The objc stub trampoline is x86-64 assembly; other
  architectures skip the stub layer (unit still runs).
