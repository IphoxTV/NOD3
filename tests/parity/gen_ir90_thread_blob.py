#!/usr/bin/env python3
"""Regenerate src/nod3_ir90_thread_blob.h from src/nod3_ir90_thread_blob.c.

Freestanding x86-64, position-independent, zero relocations, zero
undefined symbols; entry wrapper first. Fails loudly if any of
that stops holding. ALIGNMENT REQUIREMENT: the blob must be
emitted at a 16-byte-aligned RVA (n43_align_blob16 in the
emitter): it contains movdqa on .rodata.cst16 constants, which
fault on real Windows when the blob base is unaligned (CI47;
the Unicorn emulator does not enforce movdqa alignment). The produced PE has no C dependency: this is
a dev-time compile of audited reference C, like decimal15/args.

Run: python3 tests/parity/gen_ir90_thread_blob.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "src/nod3_ir90_thread_blob.c"
OUT = ROOT / "src/nod3_ir90_thread_blob.h"
LINKER = """
SECTIONS {
  .blob 0 : {
    *(.text.n90_entry)
    *(.text.n90_worker)
    *(.text*)
    *(.rodata*)
  }
  /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
"""


def run(cmd):
    print("+", " ".join(str(c) for c in cmd))
    subprocess.run([str(c) for c in cmd], check=True)


def main():
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        obj = tmp / "blob.o"
        elf = tmp / "blob.elf"
        raw = tmp / "blob.bin"
        script = tmp / "blob.ld"
        script.write_text(LINKER)
        run(["gcc", "-O2", "-std=c11", "-Wall", "-Wextra",
             "-ffreestanding", "-fno-builtin", "-fno-stack-protector",
             "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
             "-mno-red-zone", "-ffixed-rbp", "-ffixed-r15", "-fpic",
             "-march=x86-64", "-mno-avx", "-c", SRC, "-o", obj])
        run(["gcc", "-nostdlib", "-static", "-Wl,-T," + str(script),
             obj, "-o", elf])
        secs = subprocess.run(["readelf", "-S", "-W", str(obj)],
                              capture_output=True, text=True).stdout
        for line in secs.splitlines():
            parts = line.replace("[", " ").replace("]", " ").split()
            if len(parts) > 5 and parts[1] in (".bss", ".data") \
                    and int(parts[5], 16) != 0:
                print(f"non-empty writable section in blob:\n{line}")
                return 1
        undef = subprocess.run(["nm", "-u", str(elf)],
                               capture_output=True, text=True)
        if undef.stdout.strip():
            print("undefined symbols:\n" + undef.stdout)
            return 1
        reloc = subprocess.run(["readelf", "-r", str(elf)],
                               capture_output=True, text=True)
        if "R_X86_64" in reloc.stdout:
            print("relocations present:\n" + reloc.stdout)
            return 1
        syms = subprocess.run(["nm", str(elf)],
                              capture_output=True, text=True).stdout
        entry = None
        worker = None
        for line in syms.splitlines():
            parts = line.split()
            if len(parts) == 3 and parts[2] == "n90_entry":
                entry = int(parts[0], 16)
            if len(parts) == 3 and parts[2] == "n90_worker":
                worker = int(parts[0], 16)
        if entry != 0:
            print(f"n90_entry offset is {entry}, expected 0")
            return 1
        if not worker:
            print(f"n90_worker offset is {worker}, expected > 0")
            return 1
        run(["objcopy", "-O", "binary", "-j", ".blob", elf, raw])
        data = raw.read_bytes()
    lines = [
        "/* Generated from nod3_ir90_thread_blob.c by",
        " * tests/parity/gen_ir90_thread_blob.py (freestanding gcc,",
        " * PIC, zero relocations, entry at offset 0).",
        " * DO NOT edit bytes independently of the reference C.",
        " * REQUIREMENT: emit at a 16-byte-aligned RVA (movdqa on",
        " * .rodata.cst16 constants; CI47 Windows 0xC0000005). */",
        "#ifndef NOD3_IR90_THREAD_BLOB_H",
        "#define NOD3_IR90_THREAD_BLOB_H",
        f"static const unsigned n90_thread_blob_size={len(data)}u;",
        f"static const unsigned n90_worker_offset={worker}u;",
        "static const unsigned char n90_thread_code[]={",
    ]
    for i in range(0, len(data), 12):
        lines.append(" " + ",".join(f"0x{b:02x}" for b in data[i:i+12]) + ",")
    lines += ["};", "#endif"]
    OUT.write_text("\n".join(lines) + "\n")
    print(f"wrote {OUT} ({len(data)} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
