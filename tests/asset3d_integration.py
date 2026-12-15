#!/usr/bin/env python3
"""Asset subset + backend selection integration (docs/gpu3d.md).

Fixtures are generated here (glTF JSON with embedded/external
buffers, PNGs with stored/Huffman zlib, filters, corruption) --
no binary fixture is checked in. Layers:

1. Everywhere: a NOD3 program imports std/asset3d.n3,
   std/scene_backend.n3 and std/gfx3d.n3 and asserts the glTF
   subset (positions/indices/material, stride, degenerate drop,
   defined errors), the PNG subset (info for any valid PNG,
   stored-block decode with all filters, defined errors), the
   asset -> g3_mesh/g3_texture/g3_render software path, and the
   pure backend-selection rules (llvmpipe is software_gl, auto
   falls back, explicit opengl does not).
2. Everywhere: the graphics pack's own PNG encoder round-trips
   through a3_png_decode (headless, stored zlib blocks).
3. Linux only: examples/general/gpu_probe.n3 (root-declared GLX
   native fn). Software/auto without DISPLAY must select the
   software backend with exit 0; explicit opengl without DISPLAY
   is exit 2. Under Xvfb (when present) a real GL context is
   probed: if the renderer string says llvmpipe the auto
   selection must be software -- llvmpipe is CPU rendering and
   is never reported as a hardware GPU.
"""
from __future__ import annotations

import base64
import binascii
import copy
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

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


# ---- fixture generation -------------------------------------------

def gltf_doc(positions, indices=None, index_type=5123,
             material=None, mode=None, stride_pad=False,
             external=False):
    """Minimal glTF 2.0 doc: one mesh, one primitive."""
    pos_bytes = b""
    for vertex in positions:
        pos_bytes += struct.pack("<3f", *vertex)
        if stride_pad:
            pos_bytes += struct.pack("<f", 99.0)
    views = [{"buffer": 0, "byteOffset": 0,
              "byteLength": len(pos_bytes)}]
    if stride_pad:
        views[0]["byteStride"] = 16
    accessors = [{"bufferView": 0, "componentType": 5126,
                  "count": len(positions), "type": "VEC3"}]
    primitive = {"attributes": {"POSITION": 0}}
    buffer = pos_bytes
    if indices is not None:
        fmt = {5121: "B", 5123: "H", 5125: "I"}[index_type]
        idx_bytes = struct.pack(f"<{len(indices)}{fmt}", *indices)
        offset = (len(buffer) + 3) // 4 * 4
        buffer = buffer.ljust(offset, b"\x00") + idx_bytes
        views.append({"buffer": 0, "byteOffset": offset,
                      "byteLength": len(idx_bytes)})
        accessors.append({"bufferView": 1,
                          "componentType": index_type,
                          "count": len(indices), "type": "SCALAR"})
        primitive["indices"] = 1
    if material is not None:
        primitive["material"] = 0
    if mode is not None:
        primitive["mode"] = mode
    doc = {
        "asset": {"version": "2.0"},
        "meshes": [{"primitives": [primitive]}],
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(buffer)}],
    }
    if material is not None:
        doc["materials"] = [material]
    if external:
        doc["buffers"][0]["uri"] = "quad.bin"
    else:
        doc["buffers"][0]["uri"] = (
            "data:application/octet-stream;base64," +
            base64.b64encode(buffer).decode())
    return doc, buffer


def png_chunk(kind, data):
    return (struct.pack(">I", len(data)) + kind + data +
            struct.pack(">I", binascii.crc32(kind + data) & 0xFFFFFFFF))


def stored_zlib(raw, bad_adler=False):
    out = bytearray(b"\x78\x01")
    pos = 0
    while True:
        block = raw[pos:pos + 65535]
        final = 1 if pos + len(block) >= len(raw) else 0
        out.append(final)
        out += struct.pack("<HH", len(block),
                           0xFFFF - len(block))
        out += block
        pos += len(block)
        if final:
            break
    adler = zlib.adler32(raw) & 0xFFFFFFFF
    if bad_adler:
        adler ^= 1
    out += struct.pack(">I", adler)
    return bytes(out)


def make_png(width, height, bit_depth, color_type, raw,
             compression="stored", plte=None, trns=None):
    ihdr = struct.pack(">IIBBBBB", width, height, bit_depth,
                       color_type, 0, 0, 0)
    if compression == "stored":
        idat = stored_zlib(raw)
    elif compression == "bad_adler":
        idat = stored_zlib(raw, bad_adler=True)
    elif compression == "fixed":
        comp = zlib.compressobj(9, zlib.DEFLATED, 15, 8,
                                zlib.Z_FIXED)
        idat = comp.compress(raw) + comp.flush()
    else:
        idat = zlib.compress(raw, 9)
    out = b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", ihdr)
    if plte is not None:
        out += png_chunk(b"PLTE", plte)
    if trns is not None:
        out += png_chunk(b"tRNS", trns)
    out += png_chunk(b"IDAT", idat) + png_chunk(b"IEND", b"")
    return out


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def filtered_rgba_png():
    """4x4 RGBA, rows filtered Sub/Up/Average/Paeth."""
    width = height = 4
    channels = 4
    rows = []
    for y in range(height):
        row = bytearray()
        for x in range(width):
            row += bytes([(x * 40 + y * 7) % 256,
                          (y * 50 + x * 3) % 256,
                          (x * 11 + y * 29) % 256,
                          200 + x + y])
        rows.append(bytes(row))
    raw = bytearray()
    prior = bytes(width * channels)
    for y, row in enumerate(rows):
        kind = y + 1  # 1,2,3,4
        raw.append(kind)
        for x in range(len(row)):
            left = row[x - channels] if x >= channels else 0
            up = prior[x]
            up_left = prior[x - channels] if x >= channels else 0
            if kind == 1:
                predictor = left
            elif kind == 2:
                predictor = up
            elif kind == 3:
                predictor = (left + up) // 2
            else:
                predictor = paeth(left, up, up_left)
            raw.append((row[x] - predictor) % 256)
        prior = row
    pixels = []
    alpha = []
    for row in rows:
        for x in range(width):
            r, g, b, a = row[x * 4:x * 4 + 4]
            pixels.append(r * 65536 + g * 256 + b)
            alpha.append(a)
    return make_png(width, height, 8, 6, bytes(raw)), pixels, alpha


def write_fixtures(tmp):
    tri_material = {
        "name": "tri",
        "pbrMetallicRoughness": {
            "baseColorFactor": [1.0, 0.5, 0.0, 0.25],
            "metallicFactor": 0.0,
        },
    }
    tri, _ = gltf_doc([(0, 0, 0), (1, 0, 0), (0, 1, 0)],
                      indices=[0, 1, 2], material=tri_material)
    (tmp / "tri.gltf").write_text(json.dumps(tri))

    quad, quad_buffer = gltf_doc(
        [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)],
        indices=[0, 1, 2, 0, 2, 3], index_type=5125,
        external=True)
    (tmp / "quad.gltf").write_text(json.dumps(quad))
    (tmp / "quad.bin").write_bytes(quad_buffer)

    sequential, _ = gltf_doc(
        [(0, 0, 0), (1, 0, 0), (0, 1, 0),
         (2, 0, 0), (3, 0, 0), (2, 1, 0)])
    (tmp / "sequential.gltf").write_text(json.dumps(sequential))

    degenerate, _ = gltf_doc(
        [(0, 0, 0), (1, 0, 0), (0, 1, 0)],
        indices=[0, 1, 1, 0, 1, 2], index_type=5121)
    (tmp / "degenerate.gltf").write_text(json.dumps(degenerate))

    strided, _ = gltf_doc(
        [(0, 0, 0), (2, 0, 0), (0, 2, 0)],
        indices=[0, 1, 2], stride_pad=True)
    (tmp / "strided.gltf").write_text(json.dumps(strided))

    def variant(name, mutate):
        doc = copy.deepcopy(tri)
        mutate(doc)
        (tmp / name).write_text(json.dumps(doc))

    (tmp / "bad_json.gltf").write_text("{not json")
    variant("bad_version.gltf",
            lambda d: d["asset"].update(version="1.0"))
    variant("bad_mode.gltf",
            lambda d: d["meshes"][0]["primitives"][0].update(mode=1))
    variant("bad_index.gltf", lambda d: d["accessors"][1].update(
        count=3) or _rewrite_indices(d, [0, 1, 7]))
    variant("truncated.gltf",
            lambda d: d["buffers"][0].update(byteLength=10 ** 6))
    variant("bad_material.gltf", lambda d: d["materials"][0][
        "pbrMetallicRoughness"].update(
            baseColorFactor=[2.0, 0.0, 0.0, 1.0]))
    variant("bad_extension.gltf",
            lambda d: d.update(extensionsRequired=["KHR_x"]))
    variant("sparse.gltf", lambda d: d["accessors"][0].update(
        sparse={"count": 1,
                "indices": {"bufferView": 0, "componentType": 5123},
                "values": {"bufferView": 0}}))
    variant("empty.gltf", lambda d: d.update(meshes=[]))
    inf_doc, _ = gltf_doc([(float("inf"), 0, 0), (1, 0, 0),
                           (0, 1, 0)], indices=[0, 1, 2])
    (tmp / "inf_position.gltf").write_text(json.dumps(inf_doc))

    rgb_raw = b"\x00\xff\x00\x00\x00\xff\x00" \
              b"\x00\x00\x00\xff\xff\xff\x00"
    (tmp / "rgb.png").write_bytes(make_png(2, 2, 8, 2, rgb_raw))
    rgba, pixels, alpha = filtered_rgba_png()
    (tmp / "rgba_filters.png").write_bytes(rgba)
    (tmp / "rgba_expected.txt").write_text(
        " ".join(str(p) for p in pixels) + "\n" +
        " ".join(str(a) for a in alpha) + "\n")
    (tmp / "gray.png").write_bytes(
        make_png(3, 1, 8, 0, b"\x00\x00\x80\xff"))
    (tmp / "compressed.png").write_bytes(
        make_png(2, 2, 8, 2, rgb_raw, compression="zlib"))
    (tmp / "palette.png").write_bytes(make_png(
        2, 1, 8, 3, b"\x00\x00\x01", compression="zlib",
        plte=b"\xff\x00\x00\x00\xff\x00"))
    (tmp / "deep.png").write_bytes(make_png(
        1, 1, 16, 2, b"\x00" + b"\x12\x34" * 3))
    (tmp / "wide.png").write_bytes(
        make_png(257, 1, 8, 2, b"\x00" + b"\x01\x02\x03" * 257))
    (tmp / "bad_adler.png").write_bytes(make_png(
        2, 2, 8, 2, rgb_raw, compression="bad_adler"))
    good = make_png(2, 2, 8, 2, rgb_raw)
    corrupt = bytearray(good)
    corrupt[-20] ^= 0xFF  # inside IDAT data, CRC now wrong
    (tmp / "bad_crc.png").write_bytes(bytes(corrupt))
    (tmp / "truncated.png").write_bytes(good[:20])
    (tmp / "bad_sig.png").write_bytes(b"NOTAPNG!" + good[8:])
    # Huffman-coded larger image (dynamic table, backrefs):
    # 64x64 RGB gradient with a repeating pattern.
    big_raw = bytearray()
    for yy in range(64):
        big_raw.append(0)
        for xx in range(64):
            big_raw += bytes([(xx * 4) % 256, (yy * 4) % 256,
                              ((xx + yy) * 2) % 256])
    (tmp / "big_huffman.png").write_bytes(
        make_png(64, 64, 8, 2, bytes(big_raw),
                 compression="zlib"))
    (tmp / "fixed_huffman.png").write_bytes(
        make_png(64, 64, 8, 2, bytes(big_raw),
                 compression="fixed"))
    (tmp / "palette_trns.png").write_bytes(make_png(
        2, 1, 8, 3, b"\x00\x00\x01", compression="zlib",
        plte=b"\xff\x00\x00\x00\xff\x00",
        trns=b"\x80"))
    # 1-bit gray: pixels 1 0 1 1 0 0 1 0 -> 0xB2
    (tmp / "gray1.png").write_bytes(
        make_png(8, 1, 1, 0, b"\x00\xb2",
                 compression="zlib"))
    # 16-bit RGB: high bytes 0x12, 0xAB, 0xFF
    (tmp / "rgb16.png").write_bytes(make_png(
        1, 1, 16, 2, b"\x00\x12\x34\xab\xcd\xff\x00",
        compression="zlib"))
    # glTF scene graph: root translates, child rotates 90deg
    # about Z and scales; same mesh instanced twice, second
    # instance mirrored (negative scale) via matrix node.
    nodes_doc, _ = gltf_doc([(0, 0, 0), (1, 0, 0), (0, 1, 0)],
                            indices=[0, 1, 2])
    import math as _math
    q = _math.sqrt(0.5)
    nodes_doc["nodes"] = [
        {"translation": [10, 0, 0], "children": [1, 2]},
        {"mesh": 0, "rotation": [0, 0, q, q],
         "scale": [2, 2, 2]},
        {"mesh": 0, "matrix": [-1, 0, 0, 0,
                               0, 1, 0, 0,
                               0, 0, 1, 0,
                               0, 5, 0, 1]},
    ]
    nodes_doc["scenes"] = [{"nodes": [0]}]
    nodes_doc["scene"] = 0
    (tmp / "nodes.gltf").write_text(json.dumps(nodes_doc))
    skin_doc = copy.deepcopy(nodes_doc)
    skin_doc["nodes"][1]["skin"] = 0
    (tmp / "skin.gltf").write_text(json.dumps(skin_doc))
    mat_doc, _ = gltf_doc(
        [(0, 0, 0), (1, 0, 0), (0, 1, 0)], indices=[0, 1, 2],
        material={"name": "leaf", "alphaMode": "MASK",
                  "alphaCutoff": 0.25, "doubleSided": True,
                  "emissiveFactor": [0.1, 0.2, 0.3],
                  "pbrMetallicRoughness": {
                      "baseColorFactor": [0, 1, 0, 0.5],
                      "metallicFactor": 0.25,
                      "roughnessFactor": 0.75}})
    (tmp / "material.gltf").write_text(json.dumps(mat_doc))
    # COLOR_0 float VEC3: red, green, blue corners averaged.
    color_doc, color_buf = gltf_doc(
        [(0, 0, 0), (1, 0, 0), (0, 1, 0)], indices=[0, 1, 2])
    col_bytes = struct.pack("<9f", 1, 0, 0, 0, 1, 0, 0, 0, 1)
    offset = (len(color_buf) + 3) // 4 * 4
    color_buf = color_buf.ljust(offset, b"\x00") + col_bytes
    color_doc["bufferViews"].append(
        {"buffer": 0, "byteOffset": offset,
         "byteLength": len(col_bytes)})
    color_doc["accessors"].append(
        {"bufferView": 2, "componentType": 5126, "count": 3,
         "type": "VEC3"})
    color_doc["meshes"][0]["primitives"][0]["attributes"][
        "COLOR_0"] = 2
    color_doc["buffers"][0]["byteLength"] = len(color_buf)
    color_doc["buffers"][0]["uri"] = (
        "data:application/octet-stream;base64," +
        base64.b64encode(color_buf).decode())
    (tmp / "vertex_color.gltf").write_text(
        json.dumps(color_doc))


def _rewrite_indices(doc, indices):
    uri = doc["buffers"][0]["uri"]
    buffer = bytearray(base64.b64decode(uri.split(",", 1)[1]))
    offset = doc["bufferViews"][1]["byteOffset"]
    buffer[offset:offset + 6] = struct.pack("<3H", *indices)
    doc["buffers"][0]["uri"] = (
        "data:application/octet-stream;base64," +
        base64.b64encode(bytes(buffer)).decode())


ASSET_PROGRAM = r'''
import "std/asset3d.n3";
import "std/scene_backend.n3";
import "std/gfx3d.n3";
capabilities file_read ".";

fn expect(name: str, cond: bool) -> int {
    if (cond) { print("PASS", name); return 0; }
    print("FAIL", name);
    return 1;
}
fn err_is(result: map, error: str) -> bool {
    return not result["ok"] and result["error"] == error;
}
fn load_text(name: str) -> str {
    let r: map = try_read_text(name);
    if (not r["ok"]) { return ""; }
    return r["value"];
}
fn load_bytes(name: str) -> list {
    let r: map = try_read_bytes(name);
    if (not r["ok"]) { return list(); }
    return r["value"];
}
fn gltf_err(name: str, error: str) -> bool {
    return err_is(a3_gltf_parse(load_text(name)), error);
}
fn png_info_err(name: str, error: str) -> bool {
    return err_is(a3_png_info(load_bytes(name)), error);
}
fn png_decode_err(name: str, error: str) -> bool {
    return err_is(a3_png_decode(load_bytes(name)), error);
}

fn main() -> int {
    var failures: int = 0;

    # ---- glTF subset ----
    let tri: map = a3_gltf_parse(load_text("tri.gltf"));
    failures = failures + expect("gltf tri ok", tri["ok"]);
    if (tri["ok"]) {
        let v: map = tri["value"];
        failures = failures + expect("gltf tri counts",
            v["vertex_count"] == 3 and v["face_count"] == 1 and
            v["mesh_count"] == 1 and v["primitive_count"] == 1);
        failures = failures + expect("gltf tri vertices",
            v["vertices"][1][0] == 1 and v["vertices"][2][1] == 1);
        failures = failures + expect("gltf tri face color",
            v["faces"][0][3] == 255 and v["faces"][0][4] == 128 and
            v["faces"][0][5] == 0);
        failures = failures + expect("gltf tri material",
            v["materials"][0]["name"] == "tri" and
            v["materials"][0]["alpha"] == 0.25 and
            not v["materials"][0]["has_base_color_texture"]);
        # Asset -> software backend: mesh validates and renders.
        let mesh: map = g3_mesh(v["vertices"], v["faces"]);
        failures = failures + expect("gltf mesh validates",
            mesh["ok"]);
        if (mesh["ok"]) {
            let proj: list = g3_perspective(60, 1, 0.1, 100)["value"];
            let view: list = g3_look_at(list(0.3, 0.3, 4),
                list(0.3, 0.3, 0), list(0, 1, 0))["value"];
            let vp: list = g3_mat_mul(proj, view);
            let frame: map = g3_render(mesh["value"],
                g3_mat_identity(), vp, 0, 0, 64, 64,
                list(0, 0, 1), list(0, 0, 0), false);
            failures = failures + expect("gltf renders software",
                frame["ok"] and frame["value"]["drawn"] == 1 and
                frame["value"]["pixels"] > 50);
        }
    }
    let quad_text: str = load_text("quad.gltf");
    failures = failures + expect("gltf external needs buffer",
        err_is(a3_gltf_parse(quad_text), "unsupported_buffer_uri"));
    let quad: map = a3_gltf_parse_buffer(
        quad_text, load_bytes("quad.bin"));
    failures = failures + expect("gltf external buffer ok",
        quad["ok"] and quad["value"]["face_count"] == 2 and
        quad["value"]["faces"][0][3] == 255);
    let seq: map = a3_gltf_parse(load_text("sequential.gltf"));
    failures = failures + expect("gltf sequential indices",
        seq["ok"] and seq["value"]["face_count"] == 2 and
        seq["value"]["faces"][1][0] == 3);
    let deg: map = a3_gltf_parse(load_text("degenerate.gltf"));
    failures = failures + expect("gltf degenerate dropped",
        deg["ok"] and deg["value"]["face_count"] == 1 and
        deg["value"]["degenerate_dropped"] == 1);
    let strided: map = a3_gltf_parse(load_text("strided.gltf"));
    failures = failures + expect("gltf byteStride",
        strided["ok"] and
        strided["value"]["vertices"][1][0] == 2 and
        strided["value"]["vertices"][2][1] == 2);
    failures = failures + expect("gltf invalid_json",
        gltf_err("bad_json.gltf", "invalid_json"));
    failures = failures + expect("gltf version",
        gltf_err("bad_version.gltf", "unsupported_gltf_version"));
    failures = failures + expect("gltf mode",
        gltf_err("bad_mode.gltf", "unsupported_primitive_mode"));
    failures = failures + expect("gltf index range",
        gltf_err("bad_index.gltf", "invalid_index"));
    failures = failures + expect("gltf truncated",
        gltf_err("truncated.gltf", "truncated_buffer"));
    failures = failures + expect("gltf material range",
        gltf_err("bad_material.gltf", "invalid_material"));
    failures = failures + expect("gltf extension",
        gltf_err("bad_extension.gltf", "unsupported_extension"));
    failures = failures + expect("gltf sparse",
        gltf_err("sparse.gltf", "unsupported_accessor"));
    failures = failures + expect("gltf empty",
        gltf_err("empty.gltf", "empty_asset"));
    failures = failures + expect("gltf inf position",
        gltf_err("inf_position.gltf", "invalid_position"));
    # Scene graph: child rotated+scaled under translated
    # root, plus a mirrored matrix instance of the same mesh.
    let nodes: map = a3_gltf_parse(load_text("nodes.gltf"));
    failures = failures + expect("gltf nodes ok", nodes["ok"]);
    if (nodes["ok"]) {
        let nv: map = nodes["value"];
        failures = failures + expect("gltf nodes counts",
            nv["node_count"] == 3 and
            nv["instance_count"] == 2 and
            nv["vertex_count"] == 6 and
            nv["face_count"] == 2);
        # Instance 1: (1,0,0) -> rotZ90*scale2 -> (0,2,0),
        # then root +10x. (0,1,0) -> (-2,0,0) -> (8,0,0).
        failures = failures + expect("gltf nodes transform",
            abs(nv["vertices"][1][0] - 10) < 0.001 and
            abs(nv["vertices"][1][1] - 2) < 0.001 and
            abs(nv["vertices"][2][0] - 8) < 0.001 and
            abs(nv["vertices"][2][1]) < 0.001);
        # Instance 2 mirrored matrix: (1,0,0)->(9,5,0) under
        # root, winding swapped so face is (3,5,4).
        failures = failures + expect("gltf nodes mirror",
            abs(nv["vertices"][4][0] - 9) < 0.001 and
            abs(nv["vertices"][4][1] - 5) < 0.001 and
            nv["faces"][1][0] == 3 and
            nv["faces"][1][1] == 5 and
            nv["faces"][1][2] == 4);
    }
    failures = failures + expect("gltf skin refused",
        gltf_err("skin.gltf", "unsupported_skin"));
    let mat: map = a3_gltf_parse(load_text("material.gltf"));
    failures = failures + expect("gltf material fields",
        mat["ok"] and
        mat["value"]["materials"][0]["alpha_mode"] == "MASK" and
        mat["value"]["materials"][0]["alpha_cutoff"] == 0.25 and
        mat["value"]["materials"][0]["double_sided"] and
        mat["value"]["materials"][0]["metallic"] == 0.25 and
        mat["value"]["materials"][0]["roughness"] == 0.75 and
        mat["value"]["materials"][0]["emissive"][1] == 0.2);
    let vcol: map =
        a3_gltf_parse(load_text("vertex_color.gltf"));
    failures = failures + expect("gltf vertex color averaged",
        vcol["ok"] and vcol["value"]["faces"][0][3] == 85 and
        vcol["value"]["faces"][0][4] == 85 and
        vcol["value"]["faces"][0][5] == 85);

    # ---- PNG subset ----
    let info: map = a3_png_info(load_bytes("rgb.png"));
    failures = failures + expect("png info rgb",
        info["ok"] and info["value"]["width"] == 2 and
        info["value"]["height"] == 2 and
        info["value"]["channels"] == 3 and
        info["value"]["chunk_types"][0] == "IHDR");
    let rgb: map = a3_png_decode(load_bytes("rgb.png"));
    failures = failures + expect("png decode rgb",
        rgb["ok"] and rgb["value"]["pixels"][0] == 16711680 and
        rgb["value"]["pixels"][1] == 65280 and
        rgb["value"]["pixels"][2] == 255 and
        rgb["value"]["pixels"][3] == 16776960 and
        rgb["value"]["alpha"][0] == 255);
    if (rgb["ok"]) {
        let tex: map = g3_texture(rgb["value"]["width"],
            rgb["value"]["height"], rgb["value"]["pixels"]);
        failures = failures + expect("png texture validates",
            tex["ok"]);
    }
    let rgba: map = a3_png_decode(load_bytes("rgba_filters.png"));
    failures = failures + expect("png decode filters ok",
        rgba["ok"]);
    if (rgba["ok"]) {
        let expected: list = split(
            load_text("rgba_expected.txt"), "\n");
        let want_pixels: list = split(expected[0], " ");
        let want_alpha: list = split(expected[1], " ");
        var all_match: bool = true;
        var i: int = 0;
        while (i < 16) {
            if (str(rgba["value"]["pixels"][i]) != want_pixels[i] or
                str(rgba["value"]["alpha"][i]) != want_alpha[i]) {
                all_match = false;
            }
            i = i + 1;
        }
        failures = failures + expect("png filters exact pixels",
            all_match);
    }
    let gray: map = a3_png_decode(load_bytes("gray.png"));
    failures = failures + expect("png decode gray",
        gray["ok"] and gray["value"]["pixels"][1] ==
        128 * 65536 + 128 * 256 + 128);
    let compressed_info: map =
        a3_png_info(load_bytes("compressed.png"));
    failures = failures + expect("png info compressed ok",
        compressed_info["ok"]);
    let compressed: map =
        a3_png_decode(load_bytes("compressed.png"));
    failures = failures + expect("png decode huffman exact",
        compressed["ok"] and
        compressed["value"]["pixels"][0] == 16711680 and
        compressed["value"]["pixels"][3] == 16776960);
    let big: map = a3_png_decode(load_bytes("big_huffman.png"));
    failures = failures + expect("png decode dynamic huffman",
        big["ok"] and len(big["value"]["pixels"]) == 4096 and
        big["value"]["pixels"][0] == 0 and
        big["value"]["pixels"][1] == 4 * 65536 + 2 and
        big["value"]["pixels"][4095] ==
            252 * 65536 + 252 * 256 + 252);
    let fixed: map =
        a3_png_decode(load_bytes("fixed_huffman.png"));
    failures = failures + expect("png decode fixed huffman",
        fixed["ok"] and
        fixed["value"]["pixels"][4095] ==
            big["value"]["pixels"][4095]);
    let palette_info: map = a3_png_info(load_bytes("palette.png"));
    failures = failures + expect("png info palette",
        palette_info["ok"] and palette_info["value"]["has_plte"]);
    let palette: map = a3_png_decode(load_bytes("palette.png"));
    failures = failures + expect("png decode palette",
        palette["ok"] and
        palette["value"]["pixels"][0] == 16711680 and
        palette["value"]["pixels"][1] == 65280 and
        palette["value"]["alpha"][0] == 255);
    let palette_trns: map =
        a3_png_decode(load_bytes("palette_trns.png"));
    failures = failures + expect("png decode palette trns",
        palette_trns["ok"] and
        palette_trns["value"]["alpha"][0] == 128 and
        palette_trns["value"]["alpha"][1] == 255);
    let gray1: map = a3_png_decode(load_bytes("gray1.png"));
    failures = failures + expect("png decode gray 1bit",
        gray1["ok"] and
        gray1["value"]["pixels"][0] == 16777215 and
        gray1["value"]["pixels"][1] == 0 and
        gray1["value"]["pixels"][2] == 16777215 and
        gray1["value"]["pixels"][7] == 0);
    let rgb16: map = a3_png_decode(load_bytes("rgb16.png"));
    failures = failures + expect("png decode 16bit high byte",
        rgb16["ok"] and rgb16["value"]["pixels"][0] ==
            0x12 * 65536 + 0xab * 256 + 255);
    let deep: map = a3_png_decode(load_bytes("deep.png"));
    failures = failures + expect("png decode deep16",
        deep["ok"] and deep["value"]["pixels"][0] ==
            0x12 * 65536 + 0x12 * 256 + 0x12);
    failures = failures + expect("png decode wide refused",
        png_decode_err("wide.png", "asset_too_large"));
    failures = failures + expect("png bad adler",
        png_decode_err("bad_adler.png", "invalid_png_data"));
    failures = failures + expect("png bad crc",
        png_info_err("bad_crc.png", "invalid_png_crc"));
    failures = failures + expect("png truncated",
        png_info_err("truncated.png", "truncated_png"));
    failures = failures + expect("png bad signature",
        png_info_err("bad_sig.png", "invalid_png"));

    # ---- backend selection (pure) ----
    failures = failures + expect("classify llvmpipe",
        scene_backend_classify_renderer(
            "llvmpipe (LLVM 20.1.2, 256 bits)") == "software_gl");
    failures = failures + expect("classify swiftshader",
        scene_backend_classify_renderer(
            "ANGLE (Google, Vulkan 1.3 SwiftShader)") ==
            "software_gl");
    failures = failures + expect("classify gdi",
        scene_backend_classify_renderer("GDI Generic") ==
            "software_gl");
    failures = failures + expect("classify hardware candidate",
        scene_backend_classify_renderer(
            "NVIDIA GeForce RTX 4070/PCIe/SSE2") ==
            "hardware_gl_candidate");
    failures = failures + expect("classify empty",
        scene_backend_classify_renderer("") == "unknown");
    let unprobed: map = scene_backend_select("auto", map());
    failures = failures + expect("select auto unprobed",
        unprobed["ok"] and
        unprobed["value"]["backend"] == "software" and
        unprobed["value"]["reason"] == "gl_not_probed" and
        unprobed["value"]["fallback"]);
    var llvmpipe: map = scene_backend_probe_template();
    set(llvmpipe, "gl_available", true);
    set(llvmpipe, "gl_renderer", "llvmpipe (LLVM 20.1.2)");
    set(llvmpipe, "gl_error", "");
    let auto_cpu: map = scene_backend_select("auto", llvmpipe);
    failures = failures + expect("select auto llvmpipe software",
        auto_cpu["ok"] and
        auto_cpu["value"]["backend"] == "software" and
        auto_cpu["value"]["reason"] ==
            "gl_is_software_renderer" and
        auto_cpu["value"]["deterministic"]);
    let explicit_cpu: map =
        scene_backend_select("opengl", llvmpipe);
    failures = failures + expect("select opengl llvmpipe honest",
        explicit_cpu["ok"] and
        explicit_cpu["value"]["backend"] == "opengl" and
        explicit_cpu["value"]["renderer_class"] == "software_gl");
    var hardware: map = scene_backend_probe_template();
    set(hardware, "gl_available", true);
    set(hardware, "gl_renderer", "AMD Radeon RX 7800 XT");
    set(hardware, "gl_error", "");
    let auto_hw: map = scene_backend_select("auto", hardware);
    failures = failures + expect("select auto hardware opengl",
        auto_hw["ok"] and
        auto_hw["value"]["backend"] == "opengl" and
        not auto_hw["value"]["fallback"]);
    var failed: map = scene_backend_probe_template();
    set(failed, "gl_error", "display_not_set");
    let auto_failed: map = scene_backend_select("auto", failed);
    failures = failures + expect("select auto failed fallback",
        auto_failed["ok"] and
        auto_failed["value"]["backend"] == "software" and
        auto_failed["value"]["reason"] == "gl_unavailable");
    failures = failures + expect("select opengl unavailable",
        err_is(scene_backend_select("opengl", failed),
               "opengl_unavailable"));
    let forced: map = scene_backend_select("software", hardware);
    failures = failures + expect("select software requested",
        forced["ok"] and
        forced["value"]["backend"] == "software" and
        forced["value"]["reason"] == "requested");
    failures = failures + expect("select invalid request",
        err_is(scene_backend_select("vulkan", hardware),
               "invalid_backend_request"));
    var bad_probe: map = map();
    set(bad_probe, "gl_available", "yes");
    failures = failures + expect("select invalid probe",
        err_is(scene_backend_select("auto", bad_probe),
               "invalid_probe"));
    let known: list = scene_backend_known();
    failures = failures + expect("known backends honest",
        len(known) == 2 and
        known[0]["name"] == "software" and
        not known[0]["needs_native"] and
        known[1]["name"] == "opengl" and
        known[1]["needs_native"] and
        not known[1]["shaders"]);

    print("failures", failures);
    if (failures > 0) { return 1; }
    return 0;
}
'''

GFX_ROUNDTRIP_PROGRAM = r'''
import "std/graphics.n3";
import "std/asset3d.n3";
import "std/gfx3d.n3";
capabilities graphics, file_read ".", file_write ".";

fn main() -> int {
    let opened: map = gfx_open(16, 16, "asset3d", "headless");
    if (not opened["ok"]) {
        print("FAIL gfx open", opened["error"]);
        return 1;
    }
    let handle: int = opened["value"]["handle"];
    let drawn: map = gfx_draw(handle, list(
        list("clear", 10, 20, 30),
        list("rect", 0, 0, 8, 16, 255, 0, 0)));
    if (not drawn["ok"]) { print("FAIL gfx draw"); return 1; }
    let presented: map = gfx_present(handle);
    if (not presented["ok"]) { print("FAIL gfx present"); return 1; }
    let saved: map = try_gfx_save(handle, "frame.png", "png");
    if (not saved["ok"]) { print("FAIL gfx save"); return 1; }
    gfx_close(handle);
    let bytes: map = try_read_bytes("frame.png");
    if (not bytes["ok"]) { print("FAIL read png"); return 1; }
    let decoded: map = a3_png_decode(bytes["value"]);
    if (not decoded["ok"]) {
        print("FAIL decode own png", decoded["error"]);
        return 1;
    }
    let v: map = decoded["value"];
    print("PASS own png roundtrip", v["width"], v["height"],
          v["pixels"][0], v["pixels"][15]);
    if (v["width"] != 16 or v["pixels"][0] != 16711680 or
        v["pixels"][15] != 10 * 65536 + 20 * 256 + 30) {
        print("FAIL own png pixels");
        return 1;
    }
    let tex: map = g3_texture(v["width"], v["height"],
                              v["pixels"]);
    if (not tex["ok"]) { print("FAIL own png texture"); return 1; }
    print("PASS own png texture");
    return 0;
}
'''


class Builder:
    def __init__(self, tmp):
        self.tmp = tmp
        self.env = {**os.environ, "NOD3_HOME": str(ROOT)}
        self.exe_suffix = ".exe" if os.name == "nt" else ""

    def build(self, source, name):
        exe = self.tmp / (name + self.exe_suffix)
        p = subprocess.run(
            [sys.executable, str(ROOT / "tools/nod3.py"), "build",
             str(source), "-o", str(exe)],
            env=self.env, text=True, capture_output=True,
            timeout=900)
        assert p.returncode == 0, (p.stdout, p.stderr)
        return exe

    def build_text(self, text, name):
        source = self.tmp / f"{name}.n3"
        source.write_text(text)
        return self.build(source, name)

    def run(self, exe, *args, env=None, timeout=300):
        return subprocess.run(
            [str(exe), *args], cwd=self.tmp,
            env=env or self.env, text=True,
            capture_output=True, timeout=timeout)


def main():
    # Structural honesty: no native/capability in the pure
    # modules; the probe is the only native declaration site.
    for module in ("std/scene_backend.n3", "std/asset3d.n3"):
        text = (ROOT / module).read_text()
        check(f"{module} has no native fn",
              not any(line.startswith("native fn")
                      for line in text.splitlines()))
        check(f"{module} declares no capabilities",
              "\ncapabilities" not in text)
    probe_text = (ROOT / "examples/general/gpu_probe.n3").read_text()
    check("gpu_probe declares native GLX in root",
          "native fn" in probe_text and
          'import "std/scene_backend.n3";' in probe_text)

    with tempfile.TemporaryDirectory() as tmp_name:
        tmp = pathlib.Path(tmp_name)
        write_fixtures(tmp)
        builder = Builder(tmp)

        exe = builder.build_text(ASSET_PROGRAM, "asset3d_test")
        p = builder.run(exe)
        passes = p.stdout.count("PASS ")
        check("asset/scene program passes",
              p.returncode == 0 and "FAIL" not in p.stdout
              and passes >= 40,
              f"rc={p.returncode} passes={passes}\n"
              f"{p.stdout}\n{p.stderr}")
        print(f"  ({passes} NOD3 assertions)")

        gfx_exe = builder.build_text(GFX_ROUNDTRIP_PROGRAM,
                                     "gfx_roundtrip")
        env = {**builder.env, "NOD3_GFX_HEADLESS": "1"}
        env.pop("DISPLAY", None)
        p = builder.run(gfx_exe, env=env)
        check("graphics PNG round-trips through a3_png_decode",
              p.returncode == 0 and
              "PASS own png texture" in p.stdout,
              f"rc={p.returncode}\n{p.stdout}\n{p.stderr}")

        if sys.platform.startswith("linux"):
            probe = builder.build(
                ROOT / "examples/general/gpu_probe.n3", "gpu_probe")
            no_display = {k: v for k, v in builder.env.items()
                          if k != "DISPLAY"}
            p = builder.run(probe, "software", env=no_display)
            check("probe software needs no display/GL",
                  p.returncode == 0 and
                  "backend=software" in p.stdout,
                  f"rc={p.returncode}\n{p.stdout}\n{p.stderr}")
            p = builder.run(probe, "auto", env=no_display)
            check("probe auto without display falls back",
                  p.returncode == 0 and
                  "backend=software" in p.stdout and
                  "fallback=true" in p.stdout and
                  "gl_error=display_not_set" in p.stdout,
                  f"rc={p.returncode}\n{p.stdout}\n{p.stderr}")
            p = builder.run(probe, "opengl", env=no_display)
            check("probe explicit opengl without display is 2",
                  p.returncode == 2 and
                  "error=opengl_unavailable" in p.stdout,
                  f"rc={p.returncode}\n{p.stdout}\n{p.stderr}")
            p = builder.run(probe, "vulkan", env=no_display)
            check("probe bad argument is 2",
                  p.returncode == 2 and
                  "error=invalid_argument" in p.stdout,
                  f"rc={p.returncode}\n{p.stdout}\n{p.stderr}")
            xvfb = shutil.which("xvfb-run")
            if xvfb:
                for request in ("auto", "opengl"):
                    p = subprocess.run(
                        [xvfb, "-a", str(probe), request],
                        cwd=tmp, env=builder.env, text=True,
                        capture_output=True, timeout=300)
                    check(f"probe {request} under Xvfb selects",
                          p.returncode == 0 and
                          "gl_renderer=" in p.stdout,
                          f"rc={p.returncode}\n"
                          f"{p.stdout}\n{p.stderr}")
                    print("  " + "\n  ".join(
                        p.stdout.strip().splitlines()))
                    if "llvmpipe" in p.stdout.lower():
                        # CPU renderer: never a hardware claim.
                        check("llvmpipe classified software_gl",
                              "renderer_class=software_gl"
                              in p.stdout, p.stdout)
                        if request == "auto":
                            check("auto on llvmpipe is software",
                                  "backend=software" in p.stdout,
                                  p.stdout)
            else:
                skip("probe under Xvfb", "xvfb-run not present")
        else:
            skip("gpu_probe GLX layer", "Linux/GLX only")

    print(f"asset3d integration: {CHECKS} checks, "
          f"{SKIPS} skips, all passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
