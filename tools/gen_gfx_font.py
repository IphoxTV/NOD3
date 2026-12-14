#!/usr/bin/env python3
"""Generate include/nod3_font_ptext.h: the proportional AA font for
the graphics pack "ptext" draw command, plus the advance table that
std/graphics.n3 gfx_text_width() must agree with exactly.

Source font: Liberation Sans Regular (system font, SIL OFL 1.1; see
the attribution in the generated header). Each glyph is rendered
once at EM=28 px with Pillow, converted to a signed distance field
(exact Euclidean distance transform, implemented here so Pillow +
numpy are the only dependencies), quantized to 4 bits over
+/-2.5 master px, nibble-packed and Ascii85-encoded. The C renderer
samples the SDF bilinearly at any size 9..28 and alpha-blends;
there is no runtime font file and nothing is linked.

Advance contract (shared with C and std/graphics.n3, keep in sync):
adv is stored in 1/1024 em. At pixel size S the pen advances
floor(adv*S/4) units of 1/256 px per glyph; gfx_text_width is
ceil(sum of those / 256). Unknown/invalid codepoints use '?';
tab is 4 spaces; CR/LF are zero width.

Usage:
  python3 tools/gen_gfx_font.py            # rewrite the header
  python3 tools/gen_gfx_font.py --check    # fail if header is stale
  python3 tools/gen_gfx_font.py --emit-nod3  # print graphics.n3 table
Font search: $NOD3_GFX_FONT, then Liberation Sans system paths.
Regenerating with a different font file changes glyphs/advances:
that is a deliberate, reviewed change, not a build step.
"""
from __future__ import annotations

import os
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
HEADER = ROOT / "include" / "nod3_font_ptext.h"
EM = 28
PAD = 2
RANGE = 2.5  # master px each side of the edge

# Printable ASCII + the contracted extras + common European/UI glyphs
# (all verified present in Liberation Sans Regular's cmap).
EXTRA = (
    "àèéìòùçñü¡¿€£°·—–‘’“”…"          # contract set
    "ÀÈÉÌÒÙÄËÏÖÜäëïöâêîôûß«»•©®™"      # European text
    "←→↑↓×÷±§"                          # UI symbols
)
CHARS = [chr(c) for c in range(32, 127)] + list(EXTRA)

FONT_CANDIDATES = [
    "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
    "/usr/share/fonts/TTF/LiberationSans-Regular.ttf",
    "/Library/Fonts/LiberationSans-Regular.ttf",
]


def find_font() -> str:
    env = os.environ.get("NOD3_GFX_FONT")
    if env:
        return env
    for cand in FONT_CANDIDATES:
        if pathlib.Path(cand).exists():
            return cand
    raise SystemExit("LiberationSans-Regular.ttf not found; "
                     "set NOD3_GFX_FONT to its path")


def edt_1d(f):
    """Exact squared Euclidean distance transform of sampled f
    (Felzenszwalb & Huttenlocher), f[i] = 0 at feature points."""
    n = len(f)
    d = [0.0] * n
    v = [0] * n
    z = [0.0] * (n + 1)
    k = 0
    v[0] = 0
    z[0] = -1e20
    z[1] = 1e20
    for q in range(1, n):
        s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2 * q - 2 * v[k])
        while s <= z[k]:
            k -= 1
            s = ((f[q] + q * q) - (f[v[k]] + v[k] * v[k])) / (2 * q - 2 * v[k])
        k += 1
        v[k] = q
        z[k] = s
        z[k + 1] = 1e20
    k = 0
    for q in range(n):
        while z[k + 1] < q:
            k += 1
        d[q] = (q - v[k]) ** 2 + f[v[k]]
    return d


def edt(mask):
    """Distance (px) from every cell to the nearest True cell."""
    import numpy as np

    h, w = mask.shape
    inf = 1e12
    tmp = np.empty((h, w), dtype=np.float64)
    for x in range(w):
        col = [0.0 if mask[y, x] else inf for y in range(h)]
        tmp[:, x] = edt_1d(col)
    out = np.empty((h, w), dtype=np.float64)
    for y in range(h):
        out[y, :] = edt_1d(list(tmp[y, :]))
    return np.sqrt(out)


def build_glyphs(font_path: str):
    import numpy as np
    from PIL import Image, ImageDraw, ImageFont

    font = ImageFont.truetype(font_path, EM)
    asc, desc = font.getmetrics()
    glyphs = []
    for ch in CHARS:
        adv = int(round(font.getlength(ch) / EM * 1024))
        # Canvas: pen origin at (PAD+16, PAD), anchor "la" = left of
        # the ascender line, so stored y0 is relative to the top of
        # the ascender box (the ptext y contract) and x0 to the pen.
        ox, oy = PAD + 16, PAD
        img = Image.new("L", (int(font.getlength(ch)) + 2 * PAD + 32,
                              asc + desc + 2 * PAD), 0)
        ImageDraw.Draw(img).text((ox, oy), ch, font=font, fill=255,
                                 anchor="la")
        a = np.asarray(img).astype(np.float64) / 255.0
        ys, xs = np.where(a > 0.02)
        if len(xs) == 0:  # space: advance only
            glyphs.append(dict(code=ord(ch), adv=adv, x0=0, y0=0,
                               w=0, h=0, data=b""))
            continue
        x0 = max(int(xs.min()) - PAD, 0)
        x1 = min(int(xs.max()) + PAD, a.shape[1] - 1)
        y0 = max(int(ys.min()) - PAD, 0)
        y1 = min(int(ys.max()) + PAD, a.shape[0] - 1)
        sub = a[y0:y1 + 1, x0:x1 + 1]
        inside = sub > 0.5
        sdf = np.where(inside, edt(~inside) - 0.5, -(edt(inside) - 0.5))
        # Coverage refines the sub-pixel edge the binary EDT rounds.
        sdf = np.where(np.abs(sdf) < 1.0, sub - 0.5, sdf)
        q = np.clip(np.round((sdf / RANGE * 0.5 + 0.5) * 15),
                    0, 15).astype(np.uint8)
        flat = q.flatten()
        packed = bytearray()
        for i in range(0, len(flat), 2):
            hi = int(flat[i])
            lo = int(flat[i + 1]) if i + 1 < len(flat) else 0
            packed.append((hi << 4) | lo)
        glyphs.append(dict(code=ord(ch), adv=adv, x0=x0 - ox,
                           y0=y0 - oy, w=int(q.shape[1]),
                           h=int(q.shape[0]), data=bytes(packed)))
    return glyphs, asc, desc


def ascii85(data: bytes) -> str:
    out = []
    for i in range(0, len(data), 4):
        chunk = data[i:i + 4]
        value = int.from_bytes(chunk.ljust(4, b"\0"), "big")
        chars = []
        for _ in range(5):
            chars.append(chr(value % 85 + 33))
            value //= 85
        out.extend(reversed(chars))
    return "".join(out)


def c_string(s: str) -> str:
    # Escape ? as \? too: Ascii85 data can contain "??x" trigraph
    # sequences, which -Werror=trigraphs (and old compilers) reject.
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') \
        .replace("?", "\\?") + '"'


def render_header(glyphs, asc, desc, font_path) -> str:
    total = sum(len(g["data"]) for g in glyphs)
    max_bytes = max(len(g["data"]) for g in glyphs)
    lines = [
        "/* GENERATED by tools/gen_gfx_font.py -- do not edit by hand.",
        " * Proportional anti-aliased font for the graphics pack",
        " * \"ptext\" command: signed-distance-field glyphs (4-bit",
        f" * nibbles over +/-{RANGE} master px at EM={EM}, Ascii85),",
        " * sampled bilinearly at sizes 9..28 and alpha-blended by",
        " * include/nod3_pack_graphics.h. No runtime font file.",
        " *",
        " * Glyph outlines derived from Liberation Sans Regular.",
        " * Digitized data copyright (c) 2010 Google Corporation",
        " * with Reserved Font Arimo, Tinos and Cousine. Copyright",
        " * (c) 2012 Red Hat, Inc. with Reserved Font Name",
        " * Liberation. Licensed under the SIL Open Font License,",
        " * Version 1.1 (https://scripts.sil.org/OFL); this derived",
        " * bitmap data is distributed under the same license.",
        " *",
        f" * {len(glyphs)} glyphs (printable ASCII + European/UI",
        f" * extras), {total} packed bytes, ascender {asc} descender",
        f" * {desc} at EM={EM}. adv is 1/1024 em; pen advance at",
        " * size S is floor(adv*S/4) units of 1/256 px (the exact",
        " * contract std/graphics.n3 gfx_text_width mirrors).",
        " * x0/y0: glyph box offset from (pen, ascender top) in",
        " * master px. Unknown codepoints render as '?'. */",
        "#ifndef NOD3_FONT_PTEXT_H",
        "#define NOD3_FONT_PTEXT_H",
        "",
        f"#define N3G_FONT_EM {EM}",
        f"#define N3G_FONT_ASC {asc}",
        f"#define N3G_FONT_DESC {desc}",
        f"#define N3G_FONT_RANGE_X2 {int(RANGE * 2)}",
        f"#define N3G_FONT_MAX_BYTES {max_bytes}",
        f"#define N3G_FONT_GLYPHS {len(glyphs)}",
        "typedef struct {",
        "    int code; int adv; /* codepoint, advance 1/1024 em */",
        "    signed char x0,y0; unsigned char w,h; /* master px */",
        "    const char* sdf; /* Ascii85 nibble-packed SDF */",
        "} N3GFontGlyph;",
        "static const N3GFontGlyph n3g_font_glyphs[N3G_FONT_GLYPHS]={",
    ]
    for g in glyphs:
        enc = ascii85(g["data"])
        lines.append(
            f'    {{{g["code"]},{g["adv"]},{g["x0"]},{g["y0"]},'
            f'{g["w"]},{g["h"]},{c_string(enc)}}},'
            f' /* {chr(g["code"])!r} */')
    lines += ["};", "#endif /* NOD3_FONT_PTEXT_H */", ""]
    return "\n".join(lines)


def render_nod3(glyphs) -> str:
    ascii_adv = [g["adv"] for g in glyphs if 32 <= g["code"] <= 126]
    extra = [g for g in glyphs if g["code"] > 126]

    def builder(name, values):
        # NOD3 list literals are capped at GP_MAXARGS (24)
        # elements, so build the table in chunks of 20.
        lines = [f"fn {name}() -> list {{",
                 "    var out: list = list();"]
        for i in range(0, len(values), 20):
            chunk = ", ".join(str(v) for v in values[i:i + 20])
            lines.append(f"    for v in [{chunk}] {{ push(out, v); }}")
        lines.append("    return out;")
        lines.append("}")
        return "\n".join(lines)

    return (
        "# GENERATED by tools/gen_gfx_font.py --emit-nod3; keep in\n"
        "# sync with include/nod3_font_ptext.h (adv in 1/1024 em).\n"
        + builder("gfx_ptext_ascii_adv", ascii_adv) + "\n"
        + builder("gfx_ptext_extra_codes",
                  [g["code"] for g in extra]) + "\n"
        + builder("gfx_ptext_extra_adv",
                  [g["adv"] for g in extra]) + "\n")


def main() -> int:
    font_path = find_font()
    glyphs, asc, desc = build_glyphs(font_path)
    if "--emit-nod3" in sys.argv:
        print(render_nod3(glyphs), end="")
        return 0
    text = render_header(glyphs, asc, desc, font_path)
    if "--check" in sys.argv:
        current = HEADER.read_text(encoding="utf-8") \
            if HEADER.exists() else ""
        if current != text:
            print("nod3_font_ptext.h is stale: rerun "
                  "tools/gen_gfx_font.py", file=sys.stderr)
            return 1
        print(f"font header current: {len(glyphs)} glyphs")
        return 0
    HEADER.write_text(text, encoding="utf-8")
    total = sum(len(g["data"]) for g in glyphs)
    print(f"wrote {HEADER.relative_to(ROOT)}: {len(glyphs)} glyphs, "
          f"{total} packed bytes, asc {asc} desc {desc}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
