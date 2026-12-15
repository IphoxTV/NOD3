# GPU opzionale leggero + asset 3D subset

Mini-spec di `std/scene_backend.n3`, `std/asset3d.n3` ed
`examples/general/gpu_probe.n3`. Nessun pack GPU; l'unico
builtin nuovo in quest'area è `__raster_shaded`, un
rasterizzatore CPU General (sotto), non un percorso GPU.

## Perché non esiste `std/gpu3d.n3`

Le dichiarazioni `native fn` sono **root-file only**: il
compilatore le rifiuta in un modulo importato
(`native declarations may only appear in the main source file`,
verificato empiricamente) e richiedono la capability esplicita
`native`, che il legacy full access non copre
(`docs/native.md`). Un wrapper OpenGL in `std/` quindi non può
esistere senza un nuovo builtin di pack — che qui non viene
aggiunto, per non appesantire il nucleo e non far trascinare
capability a chi importa solo la selezione del backend.

La divisione è la stessa già usata per l'audio
(`std/audio.n3` puro + `examples/general/native_audio.n3` root):

| Pezzo | Dove | Ruolo |
|---|---|---|
| Selezione backend | `std/scene_backend.n3` | Logica pura su una probe map (dati). Nessun import, nessuna capability. |
| Probe OpenGL | root del programma | Dichiara GLX/WGL/NSOpenGL con `native fn` e riempie la probe map. Esempio riusabile Linux/GLX: `examples/general/gpu_probe.n3`; dichiarazioni Windows/macOS: `native_gl_wgl.n3` / `native_gl_cocoa.n3`. |
| Fallback software | `std/gfx3d.n3` | Rasterizzatore puro deterministico sui comandi 2D del pack graphics. È il fallback definito, non un ripiego implicito. |
| Scena compilata | `std/scene3d.n3` (`s3_compile`/`s3_render_compiled`) | Validazione una volta, buffer densi, shading per-face identico al percorso classico, raster via builtin General `__raster_shaded` (CPU, comandi bit-identici a `g3_render_shaded`). Solo General; il percorso classico `s3_render` resta puro e PE64-safe. Dettaglio in `docs/scene3d.md`. |
| Asset | `std/asset3d.n3` | glTF 2.0 JSON subset + PNG subset, puri (importa solo `std/json.n3`). |

## `std/scene_backend.n3`

```nod3
import "std/scene_backend.n3";

scene_backend_probe_template() -> map
  {gl_available:false, gl_renderer:"", gl_version:"",
   gl_vendor:"", gl_error:"not_probed"}
scene_backend_classify_renderer(renderer) -> str
  "software_gl" | "hardware_gl_candidate" | "unknown"
scene_backend_select(request, probe) -> result map
  request "auto" | "software" | "opengl"
  value {backend, reason, renderer_class, fallback, deterministic}
scene_backend_known() -> list di descrittori
  {name, kind, needs_native, needs_display, deterministic,
   shaders, note}
```

Regole di selezione:

- `"software"` seleziona sempre software (`reason="requested"`),
  senza alcuna chiamata nativa: funziona senza display e senza
  libGL.
- `"opengl"` seleziona OpenGL solo se `probe.gl_available` è
  vero — anche su renderer software, perché la richiesta è
  esplicita e `renderer_class` dice la verità — altrimenti
  errore definito `"opengl_unavailable"`, mai fallback silenzioso.
- `"auto"` seleziona OpenGL solo per un
  `hardware_gl_candidate`. Renderer GL software (llvmpipe,
  softpipe, SwiftShader, GDI Generic, Basic Render), probe
  fallita o probe mai eseguita selezionano il backend software
  deterministico con `fallback=true` e reason rispettivamente
  `"gl_is_software_renderer"`, `"gl_unavailable"`,
  `"gl_not_probed"`: llvmpipe non compra nessuna GPU e
  rinuncerebbe ai frame bit-identici di `gfx3d`.
- Errori: `"invalid_backend_request"`, `"invalid_probe"`
  (probe non-map o campo presente con tipo sbagliato),
  `"opengl_unavailable"`.

Classificazione onesta: una stringa renderer nota come CPU è
`software_gl`; qualsiasi altra stringa non vuota è solo
`hardware_gl_candidate` — la stringa è evidenza, non prova di
quale device ha eseguito il lavoro.

Il descrittore OpenGL dichiara i limiti attuali della superficie
FFI: chiamate immediate-mode stile GL 1.1, **niente shader**
(`glShaderSource` vuole `char**`, non esprimibile con i tipi
dichiarati oggi; vedi `docs/graphics.md`).

## Probe riusabile (`examples/general/gpu_probe.n3`)

Root Linux/GLX: crea un contesto GLX reale su pixmap offscreen,
legge vendor/renderer/version, fa clear + `glReadPixels` di
1 pixel e verifica colore ed `glGetError` — `gl_available` è
vero solo dopo questo controllo, ogni fallimento si nomina in
`gl_error` (`display_not_set`, `x_open_display_failed`,
`glx_choose_visual_failed`, `glx_context_failed`,
`gl_render_check_failed`). Poi `scene_backend_select` decide.

```sh
xvfb-run -a python3 tools/nod3.py run examples/general/gpu_probe.n3 -- auto
python3 tools/nod3.py run examples/general/gpu_probe.n3 -- software
xvfb-run -a python3 tools/nod3.py run examples/general/gpu_probe.n3 -- opengl
```

Exit code: `0` backend selezionato (il fallback auto a software
è una selezione, non un fallimento); `2` opengl esplicito non
disponibile o argomento errato. Output `chiave=valore` stabile
per script. Su Windows/macOS il root dichiara WGL/NSOpenGL come
negli esempi `native_gl_*` e alimenta la stessa probe map; il
file probe in sé è solo GLX, dichiarato.

### Cosa è stato davvero provato qui

Su questa VM, sotto Xvfb, il probe ha creato un contesto GL
reale e superato clear+readback, con renderer riportato
verbatim:

```
gl_version=4.5 (Compatibility Profile) Mesa 25.2.8-0ubuntu0.24.04.5
gl_vendor=Mesa
gl_renderer=llvmpipe (LLVM 20.1.2, 256 bits)
gpu_probe request=auto backend=software reason=gl_is_software_renderer renderer_class=software_gl fallback=true deterministic=true
```

**llvmpipe è rendering CPU, non una GPU hardware**, e non viene
mai riportato come tale: `auto` seleziona software, `opengl`
esplicito seleziona OpenGL con `renderer_class=software_gl`.
Nessuna GPU hardware è stata provata in questo ambiente; su una
macchina con GPU reale lo stesso probe riporterebbe la sua
stringa renderer e `auto` potrebbe selezionare `opengl`.

## `std/asset3d.n3`

Dati puri in ingresso/uscita, nessuna capability: il chiamante
legge il file (`try_read_text`/`try_read_bytes` con le proprie
capability) e passa testo o byte list (int 0..255). Risultati
nella forma `{"ok","value","error"}`. I cap coincidono con
`std/gfx3d.n3` (≤12000 vertici, ≤4000 facce, texture decodificata
≤256×256), così un asset parsato è sempre dentro i limiti del
rasterizzatore software.

### glTF 2.0 JSON subset

```nod3
a3_gltf_parse(text) -> result
a3_gltf_parse_buffer(text, buffer0_bytes_or_nil) -> result
```

Supportato: `asset.version` 2.x; albero nodi della scena di
default applicato (`matrix` column-major oppure
translation/rotation-quaternione/scale composti lungo
l'albero, istanze mesh fuse in spazio world, winding
ripristinato per istanze mirrored; documento senza nodi =
ogni mesh a identità); `mode` assente o `4` (TRIANGLES);
`attributes.POSITION` accessor float32 `VEC3`, `COLOR_0`
float `VEC3`/`VEC4` opzionale (mediato per faccia nel colore
faccia); `indices` opzionale uint8/16/32 `SCALAR` (assente =
sequenziale); `material` opzionale con
`pbrMetallicRoughness` (baseColorFactor, metallic/roughness),
`alphaMode`/`alphaCutoff`, `doubleSided`, `emissiveFactor`
riportati nei materiali; `byteStride` nei
bufferView (attributi interleaved). Buffer embedded
`data:...;base64,`; in alternativa i byte del buffer 0 forniti
dal chiamante (caso `.bin` esterno, letto con la sua
`file_read`). Il base64 è decodificato in byte list da questo
modulo, perché `std/encoding.n3` decodifica in stringa, che non
può contenere NUL/controlli — i float32 dei vertici ne sono pieni.

Valore:

```
{vertices:[[x,y,z]...],
 faces:[[i,j,k,r,g,b]...],        # pronto per g3_mesh
 materials:[{name, base_color:[r,g,b], alpha, alpha_mode,
             alpha_cutoff, double_sided, metallic, roughness,
             emissive:[r,g,b], has_base_color_texture}...],
 mesh_count, node_count, instance_count, primitive_count,
 vertex_count, face_count, degenerate_dropped}
```

Triangoli degeneri (indice ripetuto) scartati e contati, perché
`g3_mesh` li rifiuta. Primitiva senza materiale: bianco.
`baseColorTexture` è riportato, non caricato.

Fuori subset, dichiarato: normali/UV/animazioni/camere
ignorate, alpha riportato ma facce opache (il rasterizzatore
software non ha alpha), `extensionsRequired` non vuota è
errore, skin e morph target sono errori definiti
(`unsupported_skin`, `unsupported_morph_target`), accessor
sparse o normalizzati sono errore, buffer esterni diversi
dal buffer 0 fornito sono errore, GLB binario non supportato.

Errori: quelli di `parse_json` passano invariati
(`invalid_json`, `too_deep`, `unsupported_byte`); poi
`invalid_gltf`, `unsupported_gltf_version`,
`unsupported_extension`, `unsupported_buffer_uri`,
`invalid_base64`, `truncated_buffer`, `invalid_buffer_view`,
`invalid_accessor`, `unsupported_accessor`,
`unsupported_primitive_mode`, `invalid_index`,
`invalid_material`, `invalid_position` (float32 non finito o
vertice trasformato oltre 1e7), `unsupported_skin`,
`unsupported_morph_target`, `empty_asset`, `asset_too_large`.
Buffer singolo ≤16 MiB.

### PNG subset

```nod3
a3_png_info(bytes) -> result
a3_png_decode(bytes) -> result
```

`a3_png_info`: qualsiasi PNG strutturalmente valido ≤4 MiB —
signature, walk dei chunk con verifica CRC32 di ogni chunk,
validazione IHDR e combinazioni bit-depth/color-type. Valore
`{width, height, bit_depth, color_type, channels, interlace,
idat_bytes, chunk_types, has_plte}`.

`a3_png_decode`: tutti i color type (gray, RGB, palette,
gray+alpha, RGBA), bit depth 1/2/4 (gray/palette, unpacked,
gray scalato a 8-bit), 8 e 16 (downconvertito al byte alto),
≤256×256, con inflate DEFLATE completo (blocchi stored,
fixed-Huffman e dynamic-Huffman): i PNG esterni ordinari
decodificano e quelli scritti da NOD3 (`try_gfx_save`) fanno
round-trip in `g3_texture(width, height, pixels)`. PLTE/tRNS
onorati. Tutti e cinque i filtri scanline sono invertiti;
Adler32 verificato e output inflato cappato alla dimensione
dichiarata dell'immagine. Valore `{width, height, channels,
color_type, pixels:[0xRRGGBB...], alpha:[0..255...]}` (alpha
255 dove il formato non ce l'ha; gray espanso a r=g=b).

Confine onesto: interlace Adam7 è l'errore definito
`unsupported_png_format` e un dizionario preset
`unsupported_png_compression`, mai un'immagine sbagliata;
`a3_png_info` descrive comunque quei file.

Errori PNG: `invalid_png`, `truncated_png`, `invalid_png_crc`,
`unsupported_png_format`, `unsupported_png_compression`,
`invalid_png_data`, `asset_too_large`.

## `__raster_shaded` (raster CPU, non GPU)

`__raster_shaded(verts_flat, faces_flat, colors_flat, mvp16,
ox, oy, w, h, bg_packed, cull_int)` rasterizza triangoli già
shaded (colori finali r,g,b 0..255 per faccia;
`bg_packed = r*65536+g*256+b`) con lo stesso clipping/culling/z-buffer/span di
`g3_render_shaded`, e ritorna `[commands, drawn, spans,
pixels, clipped]` oppure `[nil, error, 0, 0, 0]`. È un
builtin del backend General: accelera il fallback software,
non seleziona né usa una GPU, e non cambia la selezione
backend qui sopra. Il confine PE64 è dichiarato in
`docs/scene3d.md`: scena compilata = General, `s3_render`
classico = puro/PE64-safe, hash identici tra i due percorsi.

## Gate

```sh
python3 tests/asset3d_integration.py
```

Fixture generate dal test (nessun binario in repo): glTF
embedded/esterno/sequenziale/degenere/strided + 10 varianti
d'errore, PNG stored/filtri/gray/compresso/palette/16-bit/wide/
Adler/CRC/troncato/signature, asset→`g3_mesh`/`g3_render`,
PNG→`g3_texture`, round-trip encoder graphics→decode, regole di
selezione pure, e su Linux il probe GLX (software/auto/opengl
senza display; sotto Xvfb se presente, con assert che llvmpipe
resti classificato `software_gl`). Ultima esecuzione locale:
16 check, 0 skip, 53 asserzioni NOD3, tutti verdi.
