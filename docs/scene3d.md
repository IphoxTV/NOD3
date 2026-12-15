# Scene3D: `std/scene3d.n3`

A scene as **data** over `std/gfx3d.n3`: camera, lights, nodes
(mesh + standard material + transform), background and fog are
plain maps you can build by hand, print, store, diff and
validate before rendering. No scene graph objects, no hidden
state, no GPU. Mini-spec L1: this file plus the header of
`std/scene3d.n3`; evidence is `tests/scene3d_integration.py`
(shading vs an independent Python implementation of the formula
below, exact rendered pixels through fog/exposure, occlusion by
node-order swap and crossing quads, hostile validation table,
determinism across runs, gfx3d hash-anchor regression,
compiled-vs-classic bit identity).

```nod3
import "std/scene3d.n3";
fn main() -> int {
    let camera: map = s3_camera(list(0, 2, 6), list(0, 0, 0),
                                 list(0, 1, 0), 55, 0.1, 100);
    let lights: list = list(
        s3_light_ambient(list(1, 1, 1), 0.25),
        s3_light_directional(list(-1, -2, -1), list(1, 1, 1), 1),
        s3_light_point(list(2, 3, 2), list(1, 0.8, 0.6), 1, 12, 1));
    let ground: map = s3_ground_node("ground", 10,
                                     list(0.3, 0.3, 0.32))["value"];
    let grid: map = s3_grid_node("grid", 10, 10,
                                 list(0.5, 0.55, 0.6))["value"];
    let cube: map = s3_node("cube", g3_cube(2)["value"],
        s3_mat_glossy(list(0.8, 0.3, 0.2)),
        list(0, 1, 0), list(0, 0.6, 0), list(1, 1, 1));
    let ball_mesh: map = g3_sphere(0.8, 12, 18,
                                   list(255, 255, 255))["value"];
    let ball: map = s3_node("ball", ball_mesh,
        s3_mat_metal(list(0.9, 0.85, 0.8), 0.3),
        list(1.8, 0.8, 0.5), list(0, 0, 0), list(1, 1, 1));
    let nodes: list = list(ground, grid, cube, ball);
    let fog: map = s3_fog_linear(list(0.05, 0.07, 0.1), 8, 40);
    let scene: map = s3_scene_ex(camera, lights, nodes,
                                 list(0.05, 0.07, 0.1), fog, 1);
    print(s3_describe(scene)["value"]);
    let r: map = s3_render(scene, 0, 0, 320, 240);
    print(r["ok"], r["value"]["hash"], r["value"]["pixels"]);
    return 0;
}
```

Importing `std/scene3d.n3` also imports `std/gfx3d.n3`
(relative import, same convention as `std/plan.n3`), so the
`g3_*` mesh builders are in scope. No capability declaration:
pure computation, the output is gfx3d rect-span commands you
hand to the graphics pack yourself. Constructors return plain
data and do not validate; validation is one explicit step
(`s3_validate`), and `s3_render` always validates first, so a
forged or hand-edited scene map gets the same checks as a
constructed one.

## The scene data model

```text
{"kind": "scene3d", "version": 1,
 "camera": {"kind": "camera", "eye": [x,y,z],
            "target": [x,y,z], "up": [x,y,z],
            "fov_deg": 55, "near": 0.1, "far": 100},
 "lights": [ {"kind": "ambient", "color": [r,g,b],
              "intensity": 0.25},
             {"kind": "directional", "direction": [x,y,z],
              "color": [r,g,b], "intensity": 1},
             {"kind": "point", "position": [x,y,z],
              "color": [r,g,b], "intensity": 1,
              "range": 12, "decay": 1} ],
 "nodes": [ {"kind": "node", "name": "cube",
             "mesh": <gfx3d mesh map>,
             "material": {"kind": "material",
                          "albedo": [r,g,b],
                          "roughness": 0.6, "metallic": 0,
                          "emissive": [r,g,b],
                          "emissive_intensity": 1,
                          "texture_kind": "none",
                          "texture_scale": 1,
                          "texture_color": [r,g,b],
                          "texture_strength": 0},
             "position": [x,y,z],
             "rotation": [rx,ry,rz],   // euler radians
             "scale": [x,y,z], "visible": true,
             "cast_shadow": true,
             "receive_shadow": true} ],
 "background": [r,g,b],
 "fog": {"kind": "fog", "mode": "linear", "color": [r,g,b],
         "near": 8, "far": 40, "density": 0} or nil,
 "exposure": 1,
 "shadows": {"kind": "shadows", "strength": 0.6,
             "bias": 0.02, "softness": 0} or nil,
 "posterize": 0}   // 0 = off, else levels per channel
```

Rules that are easy to get wrong, stated once:

- Colors are linear `list(r, g, b)` floats in 0..1 (emissive
  components may reach 4). They are written to the 8-bit
  framebuffer directly after exposure and clamping; no gamma
  or tone curve beyond that is applied or implied. Mesh face
  colors are ignored: the material is the color.
- A directional light's `direction` is the direction the light
  **travels** (from the sun toward the scene); shading uses
  `L = -direction`.
- A point light attenuates as `clamp(1 - d/range, 0, 1)^decay`;
  `range: 0` means no cutoff (attenuation 1 at any distance).
  At or beyond `range` the contribution is 0.
- Node transform is either `matrix` (row-major 16, the gfx3d
  convention) **or** `position`/`rotation`/`scale`, composed
  `T * Rz * Ry * Rx * S`. Giving both is a validation error.
  A mirrored transform (negative determinant, e.g. scale
  `list(-1, 1, 1)`) has its face winding swapped during the
  merge, so culling and normals stay outward.
- Defaults: `lights`/`nodes` empty, `background` black, `fog`
  nil, `exposure` 1, `shadows` nil (off), `posterize` 0
  (off); camera `up` +Y, `fov_deg` 55, `near` 0.1,
  `far` 100 (eye and target are required); material albedo
  white, roughness 0.8, metallic 0, emissive black,
  emissive_intensity 1; node name `""`, visible, identity
  transform; light color white, intensity 1, point range 0,
  decay 1; material texture `none`/scale 1/strength 0; node
  `cast_shadow`/`receive_shadow` true. Sub-object `kind` may
  be omitted except on lights, where it discriminates.
- Procedural textures are material data: `texture_kind` is
  `checker`, `stripes`, `waves` (4 quantized levels),
  `speckle` (deterministic cell hash) or `radial` (6-band
  fade from the world origin); the pattern is evaluated at
  the face centroid in world space and the albedo mixes
  toward `texture_color` by `texture_strength * pattern`
  before the BRDF. Flat per face, like the shading; mesh uvs
  remain carried but ignored.
- Directional shadows are scene data (`shadows`): each face
  ray-casts from its centroid (lifted by `bias` along the
  normal) toward every directional light against the
  `cast_shadow` faces -- one ray, or 4 XZ-offset taps when
  `softness > 0` -- and the blocked fraction scales that
  light's direct term by `1 - strength * blocked`. Ambient,
  emissive and point lights are never shadowed. The classic
  path casts per render; the compiled path bakes the factors
  at `s3_compile` (camera-independent), moving a caster via
  `s3_compiled_set_transform` sets `shadows_stale` in the
  render value, and `s3_compiled_rebake_shadows` recomputes
  them. Per-frame dynamic nodes should be
  `cast_shadow: false` so the bake stays valid.
- `posterize` (0 = off, else 2..256 levels per channel)
  quantizes final face bytes. Declared low-poly style; it
  also merges raster span runs where neighbouring faces
  shade alike, which is the real budget once textures and
  shadows fragment face colours (span cap 9998).
- Non-empty node names must be unique. Unknown fields anywhere
  are validation errors, not silently kept.

`s3_validate(scene)` returns the **canonical** scene: defaults
filled, node transforms as `matrix` only, meshes copied through
`g3_mesh`. A canonical scene re-validates, and mutating the
caller's original maps afterwards cannot change it. The input
is never mutated.

## API

Constructors (plain data, no validation):

- `s3_camera(eye, target, up, fov_deg, near, far)`
- `s3_light_ambient(color, intensity)`,
  `s3_light_directional(direction, color, intensity)`,
  `s3_light_point(position, color, intensity, range, decay)`
- `s3_material(albedo, roughness, metallic)`,
  `s3_material_standard(albedo, roughness, metallic, emissive,
  emissive_intensity)`, presets `s3_mat_matte(albedo)`
  (roughness 0.95), `s3_mat_glossy(albedo)` (0.25),
  `s3_mat_metal(albedo, roughness)` (metallic 1),
  `s3_mat_emissive(color, intensity)`
- `s3_node(name, mesh, material, position, rotation, scale)`,
  `s3_node_matrix(name, mesh, material, matrix)`
- `s3_fog_linear(color, near, far)`,
  `s3_fog_exp2(color, density)`
- `s3_scene(camera, lights, nodes, background)`,
  `s3_scene_ex(camera, lights, nodes, background, fog,
  exposure)`, `s3_scene_full(..., shadows)`
- `s3_mat_textured(material, kind, scale, color, strength)`
  (copy, input untouched), `s3_shadows(strength, bias,
  softness)`, `s3_node_shadow(node, cast, receive)`,
  `s3_trs_matrix(position, rotation, scale)` (scalar
  `T * Rz * Ry * Rx * S` for `s3_compiled_set_transform`)

Result-returning (`{ok, value, error, repairs}`, repairs a list
of `{field, problem, repair}` in the `std/schema.n3`
convention, collected across the whole scene, empty on
success):

- `s3_validate(scene)` → canonical scene.
- `s3_render(scene, ox, oy, w, h)` (back-face culling on) and
  `s3_render_ex(scene, ox, oy, w, h, cull)` → `{commands,
  triangles, drawn, spans, pixels, clipped, nodes, nodes_total,
  lights, hash, background}`. `commands` are gfx3d rect spans
  starting with a clear of the viewport rect to the background;
  `hash` is `g3_commands_hash(commands)`, deterministic for a
  given scene and viewport. An empty or fully invisible scene
  renders the clear rect only.
- `s3_compile(scene)` → compiled scene (below): validates
  once, flattens to dense buffers.
- `s3_render_compiled(compiled, camera_or_nil, ox, oy, w, h,
  cull)` → the same value shape as `s3_render_ex`, bit-identical
  commands and hash for the same scene/viewport/camera.
  `camera_or_nil` nil reuses the compiled camera; a camera map
  is validated per render (the scene is not).
- `s3_compiled_set_transform(compiled, name, matrix16)` →
  moves one named node in place (value is the same compiled
  map); only that node's world vertices, normals (matrix
  cofactor times the stored local normal) and centroids are
  recomputed, mirrored winding flips included. Moving a
  `cast_shadow` node marks the baked shadows stale.
- `s3_compiled_rebake_shadows(compiled)` → recomputes the
  baked shadow factors from the current buffers and clears
  `shadows_stale`; a no-op success when shadows are off.
- `s3_shade_point(material, lights, normal, point, eye)` →
  linear RGB list, unclamped, emissive and ambient included,
  no fog/exposure. Material and lights are validated exactly
  as in a scene.
- `s3_bounds(scene)` → `{min, max, center, radius}` over the
  visible nodes in world space (radius is the half diagonal);
  nothing visible is `empty_scene`.
- `s3_describe(scene)` → one-line summary string.
- `s3_ground_node(name, size, color)` → node with a matte
  ground plane at y=0 (normal +Y, two triangles);
  `s3_grid_node(name, size, divisions, color)` → node with a
  grid of thin quads in the XZ plane lifted 0.01 above y=0 so
  it does not z-fight a ground plane, slightly emissive so it
  stays readable under weak light. Line width is
  `size/divisions*0.05`; divisions 1..64.

## Compiled scenes (compile once, render many)

`s3_compile(scene)` is for animation: it runs the full
`s3_validate` exactly once and flattens the canonical scene
into dense buffers in the same node/vertex/face order the
classic merge uses — flat world-space `verts` (xyz per visible
vertex), flat `faces` (index triples, mirrored winding swap
already applied), flat per-face `normals` and `centroids`,
one canonical material reference per face in `materials`, the
canonical camera/lights/fog/background/exposure, and
`node_ranges` (name → visible flag, vertex/face start+count,
flat local vertices, current matrix, mirrored flag) for every
non-empty node name. Invisible nodes contribute no buffers
(counts 0); unnamed nodes render but cannot be moved by name.

`s3_render_compiled` shades each face with the identical
pipeline (standard material + procedural texture, baked
shadow factor, fog, exposure, posterize, byte rounding)
over precomputed flat light/material packs -- a scalar core
with no per-face list allocation or map lookups, shared with
the classic path so colours stay bit-identical,
flattens the final color as r,g,b bytes per face, and
rasterizes through the General
`__raster_shaded` builtin, whose commands are identical to
`g3_render_shaded`'s. An empty compiled scene renders the
background clear rect without calling the builtin, exactly
like the classic path. `s3_compiled_set_transform` validates
the matrix like a node matrix (16 finite numbers within 1e6)
and recomputes only that node; a mirrored↔unmirrored change
swaps winding indices in place, and moving an invisible node
is a defined no-op for rendering. A compiled value is opaque:
build it with `s3_compile`, move nodes with
`s3_compiled_set_transform`, do not forge the buffers
(structural forgery is `compiled_invalid`).

**Backend boundary:** compiled rendering is General-backend
only (`__raster_shaded` is a General builtin; it is a CPU
rasterizer, not a GPU path). The classic
`s3_render`/`s3_render_ex` path stays pure NOD3 over
`g3_render_shaded`, remains the PE64-safe route, and its
semantics and frame hashes are unchanged. Compiled-path
errors: `s3_compile` passes validation errors through;
`s3_render_compiled` adds `invalid_viewport` (same check as
classic, first), `compiled_invalid`, `scene_invalid` for a
bad camera override (repairs under `camera.*`), and the
rasterizer's own error (e.g. `too_many_spans`);
`s3_compiled_set_transform` adds `unknown_node` and
`invalid_transform`. `examples/app/island.n3` is the worked
example: compile once, per frame move only the dynamic nodes
and pass the orbiting camera.

## How rendering works

Every visible node is transformed to world space and merged
into **one** mesh; each face is shaded once in world space at
its centroid with the formula below, fog is applied per face,
and the merged mesh plus the precomputed final face colors go
to `g3_render_shaded` (the one additive gfx3d extension: same
clipping, culling, spans and result shape as `g3_render`, but
the caller supplies the final flat color of every face and no
directional shading is applied; `g3_render`/`g3_render_ex`
semantics and frame hashes are unchanged, pinned by the
blocco A/B unit anchors). There is exactly one z-buffer for
the whole scene, so occlusion between nodes is per-pixel,
never painter's order: swapping node order does not change
the frame hash, and crossing quads split along their
intersection line. Both are tested.

### The shading formula (exact)

```text
r = max(roughness, 0.04);  alpha = r^2;  alpha2 = alpha^2
albedo = mix(albedo, texture_color,
             texture_strength * pattern(centroid))
F0 = mix(0.04, albedo, metallic)              (per channel)
diffuse_albedo = albedo * (1 - metallic)
out = emissive * emissive_intensity
    + (diffuse_albedo + F0) * sum_ambient(color * intensity)
N flips toward the camera when dot(N, V) < 0   (two-sided)
per directional/point light, L toward the light,
radiance = color * intensity * attenuation
  (attenuation = shadow factor for directional lights,
   range falloff for point lights):
  D = alpha2 / (pi * (NdotH^2 * (alpha2 - 1) + 1)^2)   (GGX)
  k = (r + 1)^2 / 8;  G1(x) = x / (x * (1 - k) + k)
  G = G1(NdotL) * G1(NdotV)                             (Smith)
  F = F0 + (1 - F0) * (1 - VdotH)^5                    (Schlick)
  spec = pi * D * G * F / (4 * NdotL * NdotV)
  out += radiance * NdotL * (diffuse_albedo + spec)
```

Diffuse carries no `1/pi` and spec carries `pi`, so a head-on
intensity-1 light on a white matte surface reads about 1.0.
The `F0` ambient term is the declared environment
approximation: without it metals (diffuse 0) would be black
outside direct specular highlights. A zero normal (degenerate
face) or a point light exactly at the shading point
contributes no direct light. Final color: `* exposure`, then
fog mix, clamp 0..1, round to byte (`floor(c * 255 + 0.5)`),
then optional posterize. Fog color and the background clear
are display-space colors (neither is exposed, and the clear
byte is posterized like a face), so a fully fogged face
whose fog color equals the background lands exactly on the
clear color at any exposure/posterize.

Fog factor at face-centroid distance `d`: linear
`clamp((d - near) / (far - near), 0, 1)`; exp2
`1 - exp(-(density * d)^2)`.

## Validation, errors, caps

Validation collects every problem it can find (repairs capped
at 128 entries) and names the field path, e.g.
`nodes[0].material.roughness`, `lights[1].direction`,
`camera.fov_deg`. Problem codes: `missing`, `type:<actual>`,
`range`, `length`, `value:<actual>`, `unknown_field`,
`duplicate_name`, `degenerate`, `too_many`, plus the gfx3d
mesh errors (`invalid_mesh`, `mesh_too_large`) for forged
meshes. Meshes are fully re-validated and copied; vertex
components are bounded (positions within 1e6, uvs within 1e4)
so world transforms cannot overflow into a runtime non-finite
error, and length caps are checked before iterating, so a
forged huge list is refused without walking it.

Errors: `scene_invalid` (any repair), `scene_too_large`
(visible totals beyond the rasterizer caps, when nothing else
is wrong), `invalid_viewport`, `empty_scene` (bounds only),
`shade_invalid`, `invalid_ground`, `invalid_grid`,
`compiled_invalid`, `unknown_node`, `invalid_transform`
(compiled path, above), plus gfx3d's `too_many_spans` passed
through from the rasterizer.

Caps and ranges: at most 256 nodes, 64 lights, 4000 visible
faces and 12000 visible vertices per render (the gfx3d
software-rasterizer caps), viewport 16..640 × 16..480, node
names at most 64 chars; roughness/metallic/albedo/light and
fog colors 0..1, emissive 0..4, intensities 0..16,
emissive_intensity 0..16, exposure (0, 16], decay 0..8,
fov strictly inside (1, 179), near > 0, far > near.

## Declared boundaries

- Flat per-face shading only: no per-vertex normals, no
  image textures on materials (procedural patterns only,
  evaluated at the centroid; mesh uvs are carried through
  validation but ignored at render; use `g3_render_ex`
  directly for a textured single mesh).
- Shadows are per-face ray-casts for directional lights
  only, averaged over 4 coverage samples spread over the
  receiver face (centroid + halfway to each vertex; softness
  adds 4 taps per sample offset perpendicular to the light),
  two-sided like the lighting, so inward-wound receivers
  still get shadows (no point-light shadows, no shadow map,
  no per-pixel edges); compiled factors are baked and go
  stale when a caster moves until rebaked. No
  transparency/alpha,
  no environment map beyond the ambient `F0` term, no tone
  mapping beyond exposure + clamp (+ optional posterize),
  no gamma conversion.
- Fog and point-light attenuation are evaluated per face at
  its centroid, not per pixel; large faces show it.
- Two-sided lighting: with `cull=false` a back face is lit
  with its normal flipped toward the camera. `cull=true`
  declares outward CCW winding: back faces are then neither
  shaded nor rasterized. A mesh wound inward must render
  with `cull=false` until its winding is fixed at the
  source; `g3_lathe`/`g3_sphere`/`g3_cone` are outward
  since 2026-12-15 and the Island renders with `cull=true`.
- Roughness is clamped to at least 0.04 inside the BRDF so
  the GGX peak stays finite; a roughness-0 face still
  produces a very tight, very bright highlight that clamps.
- One merged mesh per render means the gfx3d caps above are
  scene caps. The compiled path keeps the same caps (they are
  validation caps) and rasterizes the same merged geometry
  through `__raster_shaded`; it removes per-render validation
  and merge cost, not the caps.
