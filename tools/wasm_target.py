"""WebAssembly/WASI target detection and build (M11), shared by
tools/nod3.py (`wasm` command) and tests/wasm_parity.py.

A usable toolchain is one of:
  - emcc (Emscripten), built as standalone WASI wasm;
  - clang with a wasi-libc sysroot: $WASI_SYSROOT, a wasi-sdk install
    ($WASI_SDK_PATH or /opt/wasi-sdk), or a system wasi-sysroot.
A usable runtime is wasmtime, wasmer, or Node.js >= 14 (built-in WASI
preview 1). Detection never downloads anything; when a piece is
missing the caller reports a defined SKIP with this evidence instead
of pretending parity was executed.
"""
from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def _sysroot_candidates() -> list[Path]:
    out = []
    for env in ("WASI_SYSROOT",):
        if os.environ.get(env):
            out.append(Path(os.environ[env]))
    for env in ("WASI_SDK_PATH",):
        if os.environ.get(env):
            out.append(Path(os.environ[env]) / "share" / "wasi-sysroot")
    out += [Path("/opt/wasi-sdk/share/wasi-sysroot"),
            Path("/usr/share/wasi-sysroot"),
            Path("/usr/lib/wasi-sysroot")]
    return out


def detect_toolchain() -> dict | None:
    """{'kind': 'emcc'|'clang', 'cmd': [...], 'describe': str} or None."""
    emcc = shutil.which("emcc")
    if emcc:
        return {"kind": "emcc", "cmd": [emcc],
                "describe": f"emcc at {emcc}"}
    sdk_clang = None
    for base in (os.environ.get("WASI_SDK_PATH"), "/opt/wasi-sdk"):
        if base and (Path(base) / "bin" / "clang").exists():
            sdk_clang = str(Path(base) / "bin" / "clang")
            break
    clang = sdk_clang or shutil.which("clang")
    if clang:
        for sysroot in _sysroot_candidates():
            if (sysroot / "lib" / "wasm32-wasi" / "libc.a").exists() or \
               (sysroot / "lib" / "wasm32-wasip1" / "libc.a").exists():
                return {"kind": "clang",
                        "cmd": [clang, "--target=wasm32-wasip1",
                                f"--sysroot={sysroot}"],
                        "describe": f"clang {clang} + wasi sysroot {sysroot}"}
    return None


def detect_runtime() -> dict | None:
    for name in ("wasmtime", "wasmer"):
        path = shutil.which(name)
        if path:
            return {"kind": name, "cmd": [path],
                    "describe": f"{name} at {path}"}
    node = shutil.which("node")
    if node:
        return {"kind": "node", "cmd": [node],
                "describe": f"node WASI preview1 at {node}"}
    return None


def evidence() -> list[str]:
    """Human-readable probe results, for SKIP reports and docs."""
    lines = []
    lines.append(f"emcc: {shutil.which('emcc') or 'absent'}")
    clang = shutil.which("clang")
    lines.append(f"clang: {clang or 'absent'}")
    if clang:
        p = subprocess.run([clang, "--print-targets"], text=True,
                           capture_output=True)
        wasm = [ln.strip() for ln in p.stdout.splitlines()
                if "wasm" in ln]
        lines.append("clang wasm targets: " + (", ".join(wasm) or "none"))
    lines.append(f"wasm-ld: {shutil.which('wasm-ld') or 'absent'}")
    sysroots = [str(p) for p in _sysroot_candidates() if p.exists()]
    lines.append("wasi sysroot: " + (", ".join(sysroots) or
                                     "absent (no wasi-libc found in "
                                     "$WASI_SYSROOT, $WASI_SDK_PATH, "
                                     "/opt/wasi-sdk, /usr/share/wasi-sysroot)"))
    if clang:
        # Definitive probe: can clang actually link a WASI program?
        p = subprocess.run(
            [clang, "--target=wasm32-wasip1", "-x", "c", "-",
             "-o", os.devnull],
            input="int main(void){return 0;}\n", text=True,
            capture_output=True)
        first = [ln for ln in p.stderr.splitlines() if "error" in ln][:3]
        lines.append("clang --target=wasm32-wasip1 link probe: "
                     + ("ok" if p.returncode == 0
                        else "fails: " + "; ".join(first)))
    runtime = detect_runtime()
    lines.append("wasm runtime: " + (runtime["describe"] if runtime
                                     else "absent (no wasmtime/wasmer/node)"))
    return lines


def build_wasm(toolchain: dict, c_source: Path, out_wasm: Path) -> list[str]:
    cmd = toolchain["cmd"] + ["-O2", "-std=c11", "-Wall", "-Wextra",
                              f"-I{ROOT / 'include'}", str(c_source),
                              "-o", str(out_wasm)]
    if toolchain["kind"] == "emcc":
        cmd.insert(1, "-sSTANDALONE_WASM=1")
        cmd.append("-sSTACK_SIZE=8388608")
    else:
        cmd.append("-lm")
        # wasi-libc defaults to a 64 KiB stack; generated frames carry
        # boxed slot arrays, so declared recursion (<=256) and deep
        # call chains trap with memory OOB. 8 MiB matches a typical
        # native main-thread stack (found M13 blocco 3 running the
        # corpus for real: recursion_depth/std_regex/
        # native_many_functions trapped at 64 KiB).
        cmd.append("-Wl,-z,stack-size=8388608")
    return cmd


_NODE_RUNNER = """
const fs = require('fs');
const { WASI } = require('wasi');
const [wasmPath, workdir, ...args] = process.argv.slice(2);
const wasi = new WASI({ version: 'preview1',
                        args: ['program', ...args],
                        env: process.env,
                        preopens: { '.': workdir } });
(async () => {
  const bytes = fs.readFileSync(wasmPath);
  const { instance } = await WebAssembly.instantiate(
      bytes, { wasi_snapshot_preview1: wasi.wasiImport });
  try {
    process.exitCode = wasi.start(instance);
  } catch (e) {
    if (e && typeof e.code === 'number') process.exitCode = e.code;
    else throw e;
  }
})();
"""


def run_wasm(runtime: dict, wasm: Path, workdir: Path,
             args: list[str], stdin: str | None,
             env: dict, timeout: int = 60) -> subprocess.CompletedProcess:
    if runtime["kind"] == "node":
        runner = workdir / "_nod3_wasi_runner.js"
        runner.write_text(_NODE_RUNNER, encoding="utf-8")
        cmd = runtime["cmd"] + ["--no-warnings", str(runner),
                                str(wasm), str(workdir), *args]
        return subprocess.run(cmd, cwd=workdir, input=stdin, text=True,
                              capture_output=True, timeout=timeout, env=env)
    # wasmtime/wasmer: preopen the workdir as "." and pass args after --.
    cmd = runtime["cmd"] + ["run", f"--dir={workdir}::.", str(wasm),
                            "--", *args]
    return subprocess.run(cmd, cwd=workdir, input=stdin, text=True,
                          capture_output=True, timeout=timeout, env=env)
