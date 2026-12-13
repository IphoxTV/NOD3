#!/usr/bin/env python3
"""Self-hosted HTTP registry + bundled libs integration test.

Builds a signed registry from libs/ (make_registry.py), serves it
read-only over HTTP with a bearer token, then from the client side:
search/info/verify/install over the URL, compile+run a consumer
importing the installed packages. Hostile checks: no/wrong token,
POST, path traversal / key-file probing, write commands over HTTP,
tampered archive and tampered index served by a rogue server (the
client must refuse and install nothing), non-loopback bind without
a token, and publish-while-serving visibility.

Usage: python3 tests/registry_http_integration.py
Exit 0 iff every check passes.
"""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PKG = ROOT / "tools" / "nod3pkg.py"
FAILURES: list[str] = []
CHECKS = 0
TOKEN = "test-token-123"


def check(name: str, ok: bool, detail: str = "") -> None:
    global CHECKS
    CHECKS += 1
    print(f"{'PASS' if ok else 'FAIL'} {name}"
          + (f" -- {detail}" if detail and not ok else ""))
    if not ok:
        FAILURES.append(name)


def run(cmd, cwd=None, env=None, timeout=180):
    return subprocess.run([str(c) for c in cmd], cwd=cwd, env=env,
                          text=True, capture_output=True,
                          timeout=timeout)


def pkg(*args, **kw):
    return run([sys.executable, PKG, *args], **kw)


class Server:
    def __init__(self, registry: Path, key: Path | None,
                 token: str | None = TOKEN):
        cmd = [sys.executable, str(PKG), "registry", "serve",
               "--registry", str(registry), "--port", "0",
               "--quiet", "--json"]
        if key is not None:
            cmd += ["--key", str(key)]
        if token:
            cmd += ["--token", token]
        self.proc = subprocess.Popen(
            cmd, text=True, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE)
        line = self.proc.stdout.readline()
        self.info = json.loads(line)
        self.url = self.info["serving"]

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()


def http(url: str, method: str = "GET",
         token: str | None = TOKEN) -> int:
    req = urllib.request.Request(url, method=method)
    if token:
        req.add_header("Authorization", f"Bearer {token}")
    try:
        with urllib.request.urlopen(req, timeout=10) as resp:
            resp.read()
            return resp.status
    except urllib.error.HTTPError as exc:
        return exc.code


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="nod3_reghttp_") as tmp:
        base = Path(tmp)
        registry = base / "reg"
        key = base / "reg.key"
        p = run([sys.executable, ROOT / "libs" / "make_registry.py",
                 "--registry", registry, "--key", key])
        check("make_registry builds+verifies libs registry",
              p.returncode == 0, p.stdout + p.stderr)
        pub = Path(str(key) + ".pub")
        check("ed25519 public key written", pub.is_file())

        server = Server(registry, pub)
        try:
            url = server.url
            check("serve binds and reports URL",
                  url.startswith("http://127.0.0.1:"))
            check("healthz with token", http(url + "/") == 200)
            check("no token -> 401", http(url + "/", token=None) == 401)
            check("wrong token -> 401",
                  http(url + "/", token="nope") == 401)
            check("POST -> 405 read-only",
                  http(url + "/index.json", method="POST") == 405)
            check("key file probe -> 404",
                  http(url + "/reg.key") == 404)
            check("traversal probe -> 404",
                  http(url + "/%2e%2e/reg.key") == 404)
            check("unindexed file probe -> 404",
                  http(url + "/nod3-package.json") == 404)

            p = pkg("registry", "search", "--registry", url,
                    "--key", pub, "--token", TOKEN)
            check("search over HTTP (verified)",
                  p.returncode == 0 and "tablekit 1.0.0" in p.stdout
                  and "datekit 1.0.0" in p.stdout,
                  p.stdout + p.stderr)
            p = pkg("registry", "search", "--registry", url,
                    "--key", pub)
            check("search without token refused",
                  p.returncode == 1 and "401" in p.stderr,
                  p.stdout + p.stderr)
            p = pkg("registry", "info", "tablekit", "--registry", url,
                    "--key", pub, "--token", TOKEN)
            check("info over HTTP shows deps",
                  p.returncode == 0 and "textkit" in p.stdout
                  and "statkit" in p.stdout, p.stdout + p.stderr)
            p = pkg("registry", "verify", "--registry", url,
                    "--key", pub, "--token", TOKEN)
            check("verify over HTTP",
                  p.returncode == 0 and "4 package version" in p.stdout,
                  p.stdout + p.stderr)

            # Write commands over HTTP are refused by design.
            p = pkg("registry", "add", ROOT / "libs" / "textkit",
                    "--registry", url, "--key", key, "--token", TOKEN)
            check("publish over HTTP refused (read-only)",
                  p.returncode == 1 and "read-only" in p.stderr,
                  p.stdout + p.stderr)

            # Install tablekit+datekit: transitive textkit/statkit.
            consumer = base / "consumer"
            consumer.mkdir()
            cache = base / "cache"
            p = pkg("registry", "install", "tablekit", "datekit",
                    "--registry", url, "--key", pub,
                    "--token", TOKEN, "--project", consumer,
                    "--cache", cache)
            check("install over HTTP with transitive deps",
                  p.returncode == 0, p.stdout + p.stderr)
            lock = json.loads(
                (consumer / "nod3.lock.json").read_text())
            check("lockfile records all 4 packages + graph hashes",
                  sorted(lock["packages"]) ==
                  ["datekit", "statkit", "tablekit", "textkit"]
                  and all(len(v["graph_hash"]) == 64
                          for v in lock["packages"].values()))
            check("verified-archive cache populated",
                  cache.is_dir() and
                  len(list(cache.glob("*.nod3pkg"))) == 4)

            (consumer / "main.n3").write_text(
                'import "pkg:tablekit";\n'
                'import "pkg:datekit";\n'
                'import "pkg:textkit";\n'
                'fn main() -> int {\n'
                '    print(tb_summary("latency", [1, 2, 3, 4, 5]));\n'
                '    print(dk_format(2026, 12, 13), '
                'dk_weekday(2026, 12, 13));\n'
                '    print(tk_slug("Hello, Registry!"));\n'
                '    return 0;\n}\n')
            p = run([sys.executable, ROOT / "tools" / "nod3.py",
                     "run", consumer / "main.n3"], cwd=consumer)
            check("consumer compiles+runs installed packages",
                  p.returncode == 0
                  and "latency n=5 mean=3.00" in p.stdout
                  and "2026-12-13 6" in p.stdout
                  and "hello-registry" in p.stdout,
                  p.stdout + p.stderr)
            shutil.copy(ROOT / "libs" / "tablekit" / "test.n3",
                        consumer / "tablekit_test.n3")
            p = run([sys.executable, ROOT / "tools" / "nod3.py",
                     "run", consumer / "tablekit_test.n3"],
                    cwd=consumer)
            check("tablekit own test passes installed",
                  p.returncode == 0
                  and "tablekit test ok" in p.stdout,
                  p.stdout + p.stderr)

            # Publish while serving: visible without restart.
            extra = base / "extra-pkg"
            extra.mkdir()
            (extra / "nod3-package.json").write_text(json.dumps({
                "name": "extra-lib", "version": "0.1.0",
                "entry": "main.n3", "description": "added live",
                "dependencies": {}, "files": ["main.n3"]}))
            (extra / "main.n3").write_text(
                "fn extra_answer() -> int { return 42; }\n")
            p = pkg("registry", "add", extra, "--registry", registry,
                    "--key", key)
            check("local publish while serving", p.returncode == 0,
                  p.stdout + p.stderr)
            p = pkg("registry", "search", "extra", "--registry", url,
                    "--key", pub, "--token", TOKEN)
            check("new package visible over HTTP without restart",
                  p.returncode == 0 and "extra-lib 0.1.0" in p.stdout,
                  p.stdout + p.stderr)

            # Blocco D selective download: installing datekit (no
            # deps) from a 5-package registry fetches/verifies
            # exactly one archive, proved by the cache contents.
            solo = base / "solo"
            solo.mkdir()
            solo_cache = base / "solo-cache"
            p = pkg("registry", "install", "datekit",
                    "--registry", url, "--key", pub,
                    "--token", TOKEN, "--project", solo,
                    "--cache", solo_cache)
            check("selective install downloads only the closure",
                  p.returncode == 0
                  and len(list(solo_cache.glob("*.nod3pkg"))) == 1,
                  p.stdout + p.stderr)

            # Blocco D client config: `registry use` once, then
            # search/install with no --registry/--key flags; the
            # credential comes from the environment only.
            p = pkg("registry", "fingerprint", "--key", pub)
            check("fingerprint matches serve banner",
                  p.returncode == 0
                  and server.info.get("fingerprint") in p.stdout,
                  p.stdout + p.stderr)
            configured = base / "configured"
            configured.mkdir()
            p = pkg("registry", "use", url, "--key", pub,
                    "--project", configured)
            config_text = (configured / ".nod3" /
                           "registry.json").read_text()
            check("registry use records registry+key, no credential",
                  p.returncode == 0 and url in config_text
                  and TOKEN not in config_text
                  and '"token"' not in config_text,
                  p.stdout + p.stderr + config_text)
            env = {**os.environ, "NOD3PKG_TOKEN": TOKEN}
            p = pkg("registry", "search", cwd=configured, env=env)
            check("search via project config, no flags",
                  p.returncode == 0 and "tablekit 1.0.0" in p.stdout
                  and "registry.json" in p.stderr,
                  p.stdout + p.stderr)
            p = pkg("registry", "install", "datekit",
                    cwd=configured, env=env)
            check("install via project config, no flags",
                  p.returncode == 0
                  and (configured / ".nod3" / "packages" /
                       "datekit" / "main.n3").is_file(),
                  p.stdout + p.stderr)
            p = pkg("install", extra, cwd=configured, env=env)
            check("local source install stays offline in "
                  "configured project",
                  p.returncode == 0
                  and (configured / ".nod3" / "packages" /
                       "extra-lib" / "main.n3").is_file(),
                  p.stdout + p.stderr)
            p = pkg("registry", "use", "http://127.0.0.1:9",
                    "--key", pub, "--project", configured)
            check("registry use refuses silent retarget",
                  p.returncode == 1 and "--force" in p.stderr,
                  p.stdout + p.stderr)
            # Env defaults, no config in scope.
            env2 = {**os.environ, "NOD3PKG_TOKEN": TOKEN,
                    "NOD3PKG_REGISTRY": url,
                    "NOD3PKG_KEY": str(pub)}
            p = pkg("registry", "search", "date", cwd=base,
                    env=env2)
            check("search via $NOD3PKG_REGISTRY/$NOD3PKG_KEY",
                  p.returncode == 0 and "datekit 1.0.0" in p.stdout,
                  p.stdout + p.stderr)
            # A config storing a credential is refused outright.
            badcfg = base / "badcfg"
            (badcfg / ".nod3").mkdir(parents=True)
            (badcfg / ".nod3" / "registry.json").write_text(
                json.dumps({"registry": url, "key": str(pub),
                            "token": TOKEN}))
            p = pkg("registry", "search", cwd=badcfg, env=env)
            check("config storing a credential refused",
                  p.returncode == 1
                  and "must not store" in p.stderr,
                  p.stdout + p.stderr)
        finally:
            server.stop()

        # Non-loopback without token: refused before binding.
        p = pkg("registry", "serve", "--registry", registry,
                "--key", pub, "--host", "0.0.0.0", "--port", "0",
                timeout=30)
        check("non-loopback serve without token refused",
              p.returncode == 1 and "bearer token" in p.stderr,
              p.stdout + p.stderr)

        # Rogue server, tampered archive: serve refuses with --key;
        # without --key it serves, but the client must refuse and
        # install nothing.
        rogue = base / "rogue"
        shutil.copytree(registry, rogue)
        archive = rogue / "datekit-1.0.0.nod3pkg"
        data = bytearray(archive.read_bytes())
        data[len(data) // 2] ^= 0xFF
        archive.write_bytes(bytes(data))
        p = pkg("registry", "serve", "--registry", rogue,
                "--key", pub, "--port", "0", timeout=30)
        check("serve --key refuses tampered registry",
              p.returncode == 1 and "sha256 mismatch" in p.stderr,
              p.stdout + p.stderr)
        rogue_server = Server(rogue, None)
        try:
            victim = base / "victim"
            victim.mkdir()
            p = pkg("registry", "install", "datekit",
                    "--registry", rogue_server.url, "--key", pub,
                    "--token", TOKEN, "--project", victim)
            check("client refuses tampered archive over HTTP",
                  p.returncode == 1
                  and "sha256 mismatch" in p.stderr,
                  p.stdout + p.stderr)
            check("tampered install installed nothing",
                  not (victim / ".nod3").exists()
                  and not (victim / "nod3.lock.json").exists())
        finally:
            rogue_server.stop()

        # Rogue server, tampered index (unsigned edit): signature
        # check fires before any archive download.
        rogue2 = base / "rogue2"
        shutil.copytree(registry, rogue2)
        index_path = rogue2 / "index.json"
        index = json.loads(index_path.read_text())
        index["packages"]["datekit"]["1.0.0"]["description"] = "evil"
        index_path.write_text(json.dumps(index))
        rogue2_server = Server(rogue2, None)
        try:
            victim2 = base / "victim2"
            victim2.mkdir()
            p = pkg("registry", "install", "datekit",
                    "--registry", rogue2_server.url, "--key", pub,
                    "--token", TOKEN, "--project", victim2)
            check("client refuses tampered index over HTTP",
                  p.returncode == 1
                  and "signature mismatch" in p.stderr,
                  p.stdout + p.stderr)
            check("tampered-index install installed nothing",
                  not (victim2 / ".nod3").exists())
        finally:
            rogue2_server.stop()

        # Blocco D boundary: a tampered archive OUTSIDE the chosen
        # closure neither blocks nor is blessed by an install that
        # does not use it (it is never downloaded); search answers
        # from the verified signed index; `registry verify` (the
        # full audit) still refuses, and installing the tampered
        # package's dependent still refuses.
        rogue3 = base / "rogue3"
        shutil.copytree(registry, rogue3)
        archive = rogue3 / "statkit-1.0.0.nod3pkg"
        data = bytearray(archive.read_bytes())
        data[len(data) // 2] ^= 0xFF
        archive.write_bytes(bytes(data))
        rogue3_server = Server(rogue3, None)
        try:
            victim3 = base / "victim3"
            victim3.mkdir()
            p = pkg("registry", "install", "datekit",
                    "--registry", rogue3_server.url, "--key", pub,
                    "--token", TOKEN, "--project", victim3)
            check("unrelated tampered archive does not block "
                  "selective install",
                  p.returncode == 0, p.stdout + p.stderr)
            p = pkg("registry", "search",
                    "--registry", rogue3_server.url, "--key", pub,
                    "--token", TOKEN)
            check("verified search reads signed index only",
                  p.returncode == 0 and "statkit" in p.stdout,
                  p.stdout + p.stderr)
            p = pkg("registry", "verify",
                    "--registry", rogue3_server.url, "--key", pub,
                    "--token", TOKEN)
            check("registry verify still audits every archive",
                  p.returncode == 1
                  and "sha256 mismatch" in p.stderr,
                  p.stdout + p.stderr)
            victim4 = base / "victim4"
            victim4.mkdir()
            p = pkg("registry", "install", "tablekit",
                    "--registry", rogue3_server.url, "--key", pub,
                    "--token", TOKEN, "--project", victim4)
            check("install needing tampered archive refused",
                  p.returncode == 1
                  and "sha256 mismatch" in p.stderr
                  and not (victim4 / "nod3.lock.json").exists(),
                  p.stdout + p.stderr)
        finally:
            rogue3_server.stop()

        # Unreachable registry: defined refusal, not a traceback.
        p = pkg("registry", "search", "--registry",
                "http://127.0.0.1:1", "--key", pub, "--token", TOKEN,
                timeout=60)
        check("unreachable registry is a defined refusal",
              p.returncode == 1 and "cannot reach" in p.stderr,
              p.stdout + p.stderr)

    print(f"\n{CHECKS - len(FAILURES)}/{CHECKS} "
          "registry-http checks PASS")
    return 1 if FAILURES else 0


if __name__ == "__main__":
    raise SystemExit(main())
