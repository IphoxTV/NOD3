# NOD3 Island — a 3D game scene as data

![NOD3 Island](island.png)

`island.n3` is a small low-poly 3D scene written as plain data
(`std/scene3d.n3`): camera, ambient + directional + point
lights, 45 nodes with standard materials (matte, glossy, metal,
emissive — GGX/Smith-Schlick/Schlick per face) and procedural
textures (waves on the inner sea disc, checker grass, stripes
on house/roof/trunks, speckle on sand/rocks/canopies, all
evaluated per face at the centroid), directional shadows
ray-cast once at compile time (4 coverage samples per face x
4 soft taps, two-sided receivers; 985 of 1803 faces shadowed,
dynamic nodes are `cast_shadow=false` so the bake stays valid
while they move), posterize at 20 levels (merges raster span
runs; at 32 the orbit's far side exceeded the span cap),
linear fog, and one software z-buffer for the whole scene, so
occlusion between nodes is per-pixel, never painter's order.
The island, house, lighthouse, trees, rocks, teapot and
spinning metal ring are `std/gfx3d.n3` meshes
(lathe/cone/tube/sphere/cube/pyramid) placed by
position/rotation/scale in the scene map; the sea is sparse
far rings that fog into the sky gradient at the horizon plus
a ringed inner disc that receives the island/lighthouse
shadows. The scene renders with `cull=true`: `g3_lathe`
(and sphere/cone built on it) winds outward CCW since the
2026-12-15 fix in `std/gfx3d.n3` (before it, culling would
have dropped the near side of every lathe surface --
measured 28% of viewport pixels changed). The
scene is compiled once (`s3_compile`); per frame only the
dynamic nodes (lamp, teapot, ring, clouds) get a new
transform via `s3_compiled_set_transform` (scalar
`s3_trs_matrix`, cofactor normals) and the orbiting camera is
passed to `s3_render_compiled` — same frame hash and PNG as
the classic per-frame rebuild, shadows and textures included.

## Run it

From the repository root:

    python3 tools/nod3.py run examples/app/island.n3 headless examples/app/island.png
    python3 tools/nod3.py run examples/app/island.n3 frames examples/app/island_frame
    python3 tools/make_island_gif.py
    python3 tools/nod3.py run examples/app/island.n3 bench
    python3 tools/nod3.py run examples/app/island.n3 window

`headless` saves one deterministic 960×600 frame (576×432 scene
viewport + HUD); extra arguments, a `[png]` passed to
`bench`/`window`, or an empty path are usage errors (exit 2),
never silently ignored, and `window` with no display (or
`NOD3_GFX_HEADLESS=1`) fails defined instead of orbiting
unseen headlessly. `frames` saves 12 orbit frames (a trailing `.png` on the
prefix is stripped) and
`make_island_gif.py` assembles `island.gif` (median-cut
quantised preview, mean channel error ~0.1; the PNGs are
exact); `bench` renders 60 orbit frames including draw +
present of every frame and prints ms/frame and fps; `window` orbits in a native window until a
key press (not release) or close. The printed backend line
is honest about the path taken: `backend software …
auto-selection advisory: … (GPU path: island_gpu_wgl.n3)` —
this app always renders with the deterministic software
z-buffer, whatever the advisory selection says. Screenshot and GIF are generated artefacts,
excluded from source snapshots; regenerate with the commands
above, then recompress the PNG losslessly for the repository
copy: `python3 tools/optimize_png.py examples/app/island.png`
(1,728,798 -> 30,417 bytes, pixels identical). Regenerated and
visually checked 2026-12-15 (sky gradient actually visible,
tree shadows landing on the grass, far sea rings fogging
into the horizon; same day the `g3_lathe` winding fix flipped
the scene to `cull=true` -- drawn 1630 -> 892 triangles, spans
8727 -> 8722, 30 of 576,000 frame pixels changed): frame hash
`0383056f8d3bdbe6`, triangles 1803, drawn 892, spans 8722,
`island.gif` 373,429 bytes, 12 frames, SHA-256
`58ba9e868898d33e3d77b48623f9b58f0e21d0a6c5d030432b429bdb116bc062`
(median-cut quantisation keeps the dark background navy, as
rendered).

## Measured, with boundaries

Measured 2026-12-14 on this shared VM (load swings make
absolute numbers soft; the interleaved A/B is the honest
comparison). Before this change: original engine + original
3,148-triangle scene, bench min 48.0 / median 49.4 ms/frame
(load ~3). After: the shading core is scalar over flat
light/material packs (no per-face allocation or map lookups,
shared by classic and compiled paths), `set_transform` is
scalar with cofactor normals, and the face budget was
reallocated (stock teapot 704 faces -> 12-segment 288, lamp/
cloud/rock spheres trimmed, sea/grass/shadow receivers
added): 1,913 triangles, spans_total 512,216 over 60 orbit
frames (avg 8,537, under the 9,998 span cap at every angle;
posterize is what keeps texture/shadow colour fragmentation
inside that cap). Interleaved A/B, same session, 5 runs
each: original scene on the new engine median 24.7 / min
18.4 ms/frame; new scene (shadows + textures + posterize)
median 18.4 / min 13.1 ms/frame (≈54 fps median).
2026-12-15: that bench only built the command list and never
drew it. It now draws + presents every frame (span execution
into the 960x600 framebuffer, ~9 ms/frame of the total on
this VM), the scene is 1,803 triangles / spans_total 527,427
(avg 8,790, re-measured after the `cull=true` flip the same
day; one bench run 28.3 ms/frame), and the honest number
under swinging shared load is median ~32 ms/frame (≈31 fps)
with draw, ~23 ms without; load, not the scene, dominates
the spread between runs. Validation,
merge and the shadow ray-cast happen once at compile;
per-face shading still runs in NOD3 every frame, and
rasterization is the native General `__raster_shaded` CPU
builtin (not a GPU). The classic `s3_render` path remains
available and PE64-safe, with identical colours. Backend selection
is data (`std/scene_backend.n3`): `auto` picks OpenGL only for
a hardware renderer and falls back to this software path with a
declared reason otherwise — on this VM the GL probe
(`examples/general/gpu_probe.n3`) finds Mesa llvmpipe (CPU, not
a GPU), so `auto` stays software. Boundaries: flat per-face
shading, procedural textures only (no image textures),
directional coverage-sampled shadows baked at compile (stale
+ rebake when a caster moves), fog per face, no alpha (the
rasterizer's spans are opaque), back-face culling on
(`cull=true`; open surfaces are single-sided). Asset subset:
`std/asset3d.n3`
parses glTF 2.x with the scene node tree applied and PNG
with a full DEFLATE inflate (see `docs/gpu3d.md`); the demo
builds its meshes procedurally.

## Windows GPU probe (WGL, real hardware)

`island_gpu_wgl.n3` is the Windows hardware counterpart: a root
program (native declarations live only in the root) that opens
the graphics pack's Win32 window, creates a WGL context on its
HWND, prints `gl_vendor` / `gl_renderer` / `gl_version` exactly
as the driver reports them, and renders an immediate-mode
low-poly Island (sea, island, house, lighthouse, trees, golden
ring) with depth testing, real GL 1.1 lighting (per-face
normals, one directional light re-aimed in world space every
frame, emissive windows/lamp unlit), two procedural textures
generated as bytes and uploaded via `gluBuild2DMipmaps`
(glTexImage2D's 9 parameters exceed the FFI's 8), planar blob
shadows, and exp2 fog, for 600 frames by default
(`[frames]`, 1..3600). It prints a `features=` line naming
exactly that. It exits 3 without drawing when the
renderer is software (Microsoft GDI/Basic Render, llvmpipe,
SwiftShader) or unknown, so a green run means a hardware
renderer presented the frames; a readback grid before the final
swap verifies non-sky pixels, and fps is measured, not claimed.
On the target PC (GTX 1080) the expected line is
`renderer_class=hardware` with an NVIDIA renderer string. This
probe does not replace the deterministic software scene above:
`island.n3` remains the scene-as-data proof, this file proves
the GPU path on real Windows hardware. No shaders:
opengl32.dll exports only GL 1.1, and the shader entry points
need wglGetProcAddress plus an indirect call through the
returned pointer, which the declared FFI types cannot express
(glShaderSource also wants `char**`); no vsync control. The
lighting/texture/shadow state above is `nod3.py check`-clean
but, like the rest of this file, only proven on the target PC
when it is run there.

    python tools\nod3.py run examples\app\island_gpu_wgl.n3 600
