# NOD3 Island — a 3D game scene as data

![NOD3 Island](island.png)

`island.n3` is a small low-poly 3D scene written as plain data
(`std/scene3d.n3`): camera, ambient + directional + point
lights, 44 nodes with standard materials (matte, glossy, metal,
emissive — GGX/Smith-Schlick/Schlick per face), linear fog, and
one software z-buffer for the whole scene, so occlusion between
nodes is per-pixel, never painter's order. The island, house,
lighthouse, trees, rocks, teapot and spinning metal ring are
all `std/gfx3d.n3` meshes (lathe/cone/tube/sphere/cube/pyramid)
placed by position/rotation/scale in the scene map. The scene
is compiled once (`s3_compile`); per frame only the dynamic
nodes (lamp, teapot, ring, clouds) get a new transform via
`s3_compiled_set_transform` and the orbiting camera is passed
to `s3_render_compiled` — same frame hash and PNG as the
classic per-frame rebuild.

## Run it

From the repository root:

    python3 tools/nod3.py run examples/app/island.n3 headless examples/app/island.png
    python3 tools/nod3.py run examples/app/island.n3 frames examples/app/island_frame
    python3 tools/make_island_gif.py
    python3 tools/nod3.py run examples/app/island.n3 bench
    python3 tools/nod3.py run examples/app/island.n3 window

`headless` saves one deterministic 960×600 frame (576×432 scene
viewport + HUD); `frames` saves 12 orbit frames and
`make_island_gif.py` assembles `island.gif` (quantized preview;
the PNGs are exact); `bench` renders 60 orbit frames and prints
ms/frame and fps; `window` orbits in a native window until a
key press or close. Screenshot and GIF are generated artefacts,
excluded from source snapshots; regenerate with the commands
above.

## Measured, with boundaries

On this shared VM the classic path (scene rebuild +
validation + shading + rasterization in pure NOD3 every frame)
rendered the 3,148-triangle scene at about 252 ms/frame
(60 orbit frames). The compile-once path renders the same
60 frames, bit-identical hashes and span counts, at about
25.8 ms/frame median of 3 runs (≈39 fps, loadavg ~2.1; bench/island_opt/): validation and merge happen once,
per-face standard-material shading still runs in NOD3 every
frame, and rasterization is the native General
`__raster_shaded` CPU builtin (not a GPU). Still a proof of
scene-as-data, not a game-engine frame rate; the classic
`s3_render` path remains available and PE64-safe. Backend selection
is data (`std/scene_backend.n3`): `auto` picks OpenGL only for
a hardware renderer and falls back to this software path with a
declared reason otherwise — on this VM the GL probe
(`examples/general/gpu_probe.n3`) finds Mesa llvmpipe (CPU, not
a GPU), so `auto` stays software. No shadows, no per-vertex
normals, no material textures, flat per-face shading, fog per
face. Asset subset: `std/asset3d.n3` parses glTF 2.x triangle
primitives with PBR base color and a PNG subset (see
`docs/gpu3d.md`); the demo builds its meshes procedurally.
