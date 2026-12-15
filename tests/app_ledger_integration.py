#!/usr/bin/env python3
"""NOD3 Ledger app integration: examples/app/ledger.n3 end to end.

Contract under test (app built in parallel to this test):

    python3 tools/nod3.py run examples/app/ledger.n3 headless <db> <png>
        (from the repository root; prints lines containing the keys
        backend, rows, total_cents, added, hash and png)

Checks, without assuming the exact wording of those lines or whether
a repeat run adds a scripted entry or is idempotent:

- a fresh database is seeded (rows > 0) and the printed rows /
  total_cents agree with the SQLite file read back through Python's
  sqlite3 (transactions-like table found generically; its
  amount_cents-like column is summed when present, skipped with a
  note when not);
- the headless screenshot is a valid PNG, 960x600 (IHDR), > 5 KB;
- a ledger.wav next to the screenshot or in the cwd is validated
  (RIFF/WAVE) when the app saves one, and reported as a skip when
  it does not -- its presence is not part of the contract;
- a second run on the same database never shrinks the ledger: rows
  grow by exactly the printed `added` count when that is a small
  integer (scripted add), stay put when it is 0/false (idempotent),
  and printed rows/total stay consistent with SQLite either way;
- the standalone executable from `tools/nod3.py build` runs headless
  from an empty tmp cwd (no NOD3_HOME, no display, db/png inside
  tmp), so it must embed everything it needs from std/;
- an invalid mode argument exits nonzero, via both `nod3.py run`
  and the standalone executable, instead of hanging or succeeding.

The run-phase db/png live in a temporary directory under the repo
root and are passed as paths relative to it: the app declares file
roots "." and the capability check is lexical, so an absolute db
path (e.g. /tmp/... from the repo root) is rejected with
capability_denied while a relative path under the cwd works. The
standalone-exe phase uses a system tmp dir instead, with the exe
run from an empty cwd inside it and relative db/png names.

Every subprocess is timeout-bounded. Run: python3 tests/app_ledger_integration.py
"""
from __future__ import annotations

import os
import pathlib
import re
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time
import urllib.parse

ROOT = pathlib.Path(__file__).resolve().parents[1]
APP = ROOT / "examples" / "app" / "ledger.n3"
NOD3 = ROOT / "tools" / "nod3.py"
KEYS = ("backend", "rows", "total_cents", "added", "hash", "png")

RUN_TIMEOUT = 120      # nod3.py run: may compile compiler + app once
BUILD_TIMEOUT = 180    # nod3.py build standalone executable
EXE_TIMEOUT = 60       # standalone exe, headless
INVALID_TIMEOUT = 60   # invalid mode must fail fast, never open a window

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


def note(msg):
    print(f"note {msg}")


def headless_env(drop_nod3_home=False):
    env = dict(os.environ)
    # Prove headless really needs no display.
    for var in ("DISPLAY", "WAYLAND_DISPLAY"):
        env.pop(var, None)
    if drop_nod3_home:
        # Prove the standalone exe embeds std/ instead of finding it
        # through the environment or the repository checkout.
        env.pop("NOD3_HOME", None)
    return env


def run_cmd(label, argv, cwd, timeout, env):
    start = time.monotonic()
    try:
        proc = subprocess.run(
            [str(a) for a in argv], cwd=str(cwd), env=env, text=True,
            capture_output=True, timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        out = (exc.stdout or b"")
        err = (exc.stderr or b"")
        if isinstance(out, bytes):
            out = out.decode(errors="replace")
        if isinstance(err, bytes):
            err = err.decode(errors="replace")
        raise AssertionError(
            f"{label}: timed out after {timeout}s "
            f"(argv={argv})\nstdout:\n{out}\nstderr:\n{err}")
    elapsed_ms = int((time.monotonic() - start) * 1000)
    return proc, elapsed_ms


def tail(proc, limit=4000):
    return (f"rc={proc.returncode}\nstdout:\n{proc.stdout[-limit:]}\n"
            f"stderr:\n{proc.stderr[-limit:]}")


# ---------------------------------------------------------------- output

def _last(pattern, text):
    hits = re.findall(pattern, text, flags=re.IGNORECASE)
    return hits[-1] if hits else None


def _int_value(key, text):
    raw = _last(rf"\b{key}\b\s*(?:[:=]\s*|\s+)(-?\d[\d,_]*)", text)
    if raw is None:
        return None
    return int(raw.replace(",", "").replace("_", ""))


def parse_summary(label, stdout):
    """Extract the contract keys, tolerating `key: v`, `key=v`, `key v`."""
    for key in KEYS:
        # The png line may be `png <path>` or `png_bytes <n>`.
        pattern = r"\bpng(?:_bytes)?\b" if key == "png" else rf"\b{key}\b"
        check(f"{label} prints '{key}'",
              re.search(pattern, stdout, flags=re.IGNORECASE) is not None,
              f"stdout:\n{stdout[-4000:]}")

    backend = _last(r"\bbackend\b\s*(?:[:=]\s*|\s+)([A-Za-z0-9_.\-/]+)",
                    stdout)
    rows = _int_value("rows", stdout)
    total_cents = _int_value("total_cents", stdout)
    added_raw = _last(r"\badded\b\s*(?:[:=]\s*|\s+)([^\s,;]+)", stdout)
    hash_value = _last(r"\bhash\b\s*(?:[:=]\s*|\s+)([A-Za-z0-9_:\-]{4,})",
                       stdout)
    png_tokens = re.findall(r"([^\s'\"]+\.png)\b", stdout,
                            flags=re.IGNORECASE)

    check(f"{label} backend value", bool(backend), stdout[-2000:])
    check(f"{label} rows is an integer", rows is not None, stdout[-2000:])
    check(f"{label} total_cents is an integer", total_cents is not None,
          stdout[-2000:])
    check(f"{label} added value", bool(added_raw), stdout[-2000:])
    check(f"{label} hash value",
          bool(hash_value) and len(hash_value) >= 6, stdout[-2000:])

    added_int = None
    if added_raw is not None:
        token = added_raw.strip("'\"()[]")
        if re.fullmatch(r"-?\d[\d,_]*", token):
            added_int = int(token.replace(",", "").replace("_", ""))
        elif token.lower() in ("true", "yes"):
            added_int = 1  # at least one; exact count not printed
        elif token.lower() in ("false", "no", "none"):
            added_int = 0

    summary = {
        "backend": backend,
        "rows": rows,
        "total_cents": total_cents,
        "added_raw": added_raw,
        "added_int": added_int,
        "hash": hash_value,
        "png_token": png_tokens[-1] if png_tokens else None,
        "png_bytes": _int_value("png_bytes", stdout),
        "wav_bytes": _int_value("wav_bytes", stdout),
    }
    note(f"{label} summary: backend={backend} rows={rows} "
         f"total_cents={total_cents} added={added_raw} hash={hash_value} "
         f"png={summary['png_token']}")
    return summary


# ------------------------------------------------------------------- png

def check_png(label, path, summary=None):
    check(f"{label} png exists", path.is_file(), str(path))
    data = path.read_bytes()
    check(f"{label} png size > 5KB", len(data) > 5 * 1024,
          f"{path} is {len(data)} bytes")
    check(f"{label} png magic",
          data[:8] == b"\x89PNG\r\n\x1a\n", data[:16].hex())
    check(f"{label} png IHDR chunk",
          len(data) >= 24 and data[12:16] == b"IHDR",
          data[8:24].hex() if len(data) >= 24 else data.hex())
    width, height = struct.unpack(">II", data[16:24])
    check(f"{label} png IHDR dims 960x600",
          (width, height) == (960, 600), f"got {width}x{height}")
    check(f"{label} png IEND tail", b"IEND" in data[-16:],
          data[-16:].hex())
    if summary is not None and summary.get("png_bytes") is not None:
        check(f"{label} printed png_bytes == file size",
              summary["png_bytes"] == len(data),
              f"printed {summary['png_bytes']}, file {len(data)}")
    note(f"{label} png: {path} {width}x{height} {len(data)} bytes")
    return len(data)


# ------------------------------------------------------------------- wav

def wav_candidates(png_path, db_path, cwd):
    raw = [png_path.with_suffix(".wav"), png_path.parent / "ledger.wav",
           db_path.parent / "ledger.wav", cwd / "ledger.wav",
           ROOT / "ledger.wav", ROOT / "examples" / "app" / "ledger.wav"]
    seen, out = set(), []
    for path in raw:
        if str(path) not in seen:
            seen.add(str(path))
            out.append(path)
    return out


def snapshot(paths):
    snap = {}
    for path in paths:
        try:
            st = path.stat()
            snap[str(path)] = (st.st_size, st.st_mtime_ns)
        except OSError:
            snap[str(path)] = None
    return snap


def check_wav(label, candidates, before, summary=None):
    """Validate a freshly written ledger.wav; skip (not fail) if absent."""
    fresh = []
    for path in candidates:
        try:
            st = path.stat()
        except OSError:
            continue
        if before.get(str(path)) != (st.st_size, st.st_mtime_ns):
            fresh.append(path)
    if not fresh:
        if summary is not None and summary.get("wav_bytes"):
            check(f"{label} wav file present as printed", False,
                  f"printed wav_bytes={summary['wav_bytes']} but no new "
                  f"ledger.wav in {[str(c) for c in candidates]}")
        skip(f"{label} wav",
             "no new ledger.wav next to screenshot, db or cwd; "
             "app may not save one in headless mode")
        return None
    for path in fresh:
        data = path.read_bytes()
        check(f"{label} wav RIFF/WAVE header ({path})",
              len(data) > 44 and data[:4] == b"RIFF"
              and data[8:12] == b"WAVE",
              f"{len(data)} bytes, head={data[:16]!r}")
        note(f"{label} wav: {path} {len(data)} bytes")
    if summary is not None and summary.get("wav_bytes"):
        check(f"{label} printed wav_bytes == a wav file size",
              any(p.stat().st_size == summary["wav_bytes"] for p in fresh),
              f"printed {summary['wav_bytes']}, files "
              f"{[(str(p), p.stat().st_size) for p in fresh]}")
    return fresh


# ---------------------------------------------------------------- sqlite

def _quoted(name):
    return '"' + name.replace('"', '""') + '"'


def inspect_sqlite(label, db_path):
    check(f"{label} db exists", db_path.is_file(), str(db_path))
    head = db_path.read_bytes()[:16]
    check(f"{label} db is SQLite", head == b"SQLite format 3\x00",
          f"{db_path} head={head!r} size={db_path.stat().st_size}")

    uri = "file:" + urllib.parse.quote(str(db_path)) + "?mode=ro"
    con = sqlite3.connect(uri, uri=True)
    try:
        tables = [r[0] for r in con.execute(
            "SELECT name FROM sqlite_master WHERE type='table' "
            "AND name NOT LIKE 'sqlite_%' ORDER BY name")]
        check(f"{label} db has user tables", bool(tables),
              f"tables={tables}")

        infos = []
        for table in tables:
            columns = [r[1] for r in con.execute(
                f"PRAGMA table_info({_quoted(table)})")]
            count = con.execute(
                f"SELECT COUNT(*) FROM {_quoted(table)}").fetchone()[0]
            cents_col = None
            for col in columns:
                low = col.lower()
                if low == "amount_cents":
                    cents_col = col
                    break
                if "cents" in low or low.endswith("_cent"):
                    cents_col = cents_col or col
            score = 0
            low_name = table.lower()
            if "transact" in low_name:
                score += 100
            if any(w in low_name for w in
                   ("ledger", "entr", "movement", "moviment")):
                score += 50
            if cents_col:
                score += 40
            if any("amount" in c.lower() for c in columns):
                score += 20
            infos.append({"table": table, "columns": columns,
                          "count": count, "cents_col": cents_col,
                          "score": score})
        infos.sort(key=lambda i: (i["score"], i["count"]), reverse=True)
        chosen = infos[0]
        note(f"{label} sqlite tables: " + ", ".join(
            f"{i['table']}({i['count']} rows, cols={i['columns']})"
            for i in infos))
        note(f"{label} sqlite chosen table={chosen['table']} "
             f"cents_col={chosen['cents_col']}")

        total = None
        if chosen["cents_col"]:
            total, non_null = con.execute(
                f"SELECT COALESCE(SUM({_quoted(chosen['cents_col'])}), 0), "
                f"COUNT({_quoted(chosen['cents_col'])}) "
                f"FROM {_quoted(chosen['table'])}").fetchone()
            if non_null != chosen["count"]:
                note(f"{label} sqlite: {chosen['count'] - non_null} NULL "
                     f"{chosen['cents_col']} values ignored by SUM")
            total = int(total)
        return {**chosen, "total_cents": total}
    finally:
        con.close()


def check_sqlite_consistency(label, db_path, summary):
    info = inspect_sqlite(label, db_path)
    check(f"{label} printed rows == sqlite count",
          summary["rows"] == info["count"],
          f"printed rows={summary['rows']} but "
          f"{info['table']} has {info['count']} rows")
    if info["cents_col"]:
        check(f"{label} printed total_cents == sqlite SUM",
              summary["total_cents"] == info["total_cents"],
              f"printed total_cents={summary['total_cents']} but "
              f"SUM({info['table']}.{info['cents_col']})="
              f"{info['total_cents']}")
    else:
        skip(f"{label} sqlite total",
             f"no amount_cents-like column in {info['table']} "
             f"(cols={info['columns']}); printed total_cents="
             f"{summary['total_cents']} not cross-checked")
    return info


# -------------------------------------------------------------------- main

def main():
    check("app source exists", APP.is_file(),
          f"{APP} missing (app not built yet?)")
    check("runner exists", NOD3.is_file(), str(NOD3))

    # A wav the app drops in the repo root / app dir during this test
    # is cleaned up afterwards if it did not exist before; a
    # pre-existing file is left alone.
    repo_wavs = [ROOT / "ledger.wav",
                 ROOT / "examples" / "app" / "ledger.wav"]
    repo_wav_before = snapshot(repo_wavs)

    try:
        with tempfile.TemporaryDirectory(
                prefix=".tmp-app-ledger-", dir=ROOT) as tmp_s, \
                tempfile.TemporaryDirectory(
                    prefix="nod3-ledger-exe-") as sys_tmp_s:
            tmp = pathlib.Path(tmp_s)
            sys_tmp = pathlib.Path(sys_tmp_s)
            db = tmp / "ledger.db"
            png1 = tmp / "shot1.png"
            png2 = tmp / "shot2.png"

            # ---- first run on a fresh DB, from the repo root --------
            candidates = wav_candidates(png1, db, ROOT)
            wav_before = snapshot(candidates)
            proc, ms1 = run_cmd(
                "run1",
                [sys.executable, NOD3, "run", "examples/app/ledger.n3",
                 "headless", db.relative_to(ROOT), png1.relative_to(ROOT)],
                cwd=ROOT, timeout=RUN_TIMEOUT, env=headless_env())
            check("run1 exit 0", proc.returncode == 0, tail(proc))
            note(f"run1 elapsed {ms1} ms")
            s1 = parse_summary("run1", proc.stdout)
            check("run1 fresh DB seeded (rows > 0)", s1["rows"] > 0,
                  f"rows={s1['rows']}")
            if s1["added_int"] is not None and 0 <= s1["added_int"] <= 10:
                check("run1 rows cover printed added",
                      s1["rows"] >= s1["added_int"],
                      f"rows={s1['rows']} added={s1['added_int']}")
            if s1["png_token"] and s1["png_token"].lower().endswith(".png"):
                token_path = pathlib.Path(s1["png_token"])
                check("run1 printed png names the screenshot",
                      token_path.name == png1.name,
                      f"printed {s1['png_token']}, requested {png1}")
            png1_bytes = check_png("run1", png1, s1)
            wav1 = check_wav("run1", candidates, wav_before, s1)
            check_sqlite_consistency("run1", db, s1)

            # ---- second run on the same DB --------------------------
            # Either the scripted add happens every run (rows grow by
            # exactly `added`) or the app is idempotent (added 0/false,
            # rows/total unchanged). Do not assume which; assert the
            # printed numbers and SQLite agree with each other.
            candidates2 = wav_candidates(png2, db, ROOT)
            wav_before2 = snapshot(candidates2)
            proc, ms2 = run_cmd(
                "run2",
                [sys.executable, NOD3, "run", "examples/app/ledger.n3",
                 "headless", db.relative_to(ROOT), png2.relative_to(ROOT)],
                cwd=ROOT, timeout=RUN_TIMEOUT, env=headless_env())
            check("run2 exit 0", proc.returncode == 0, tail(proc))
            note(f"run2 elapsed {ms2} ms")
            s2 = parse_summary("run2", proc.stdout)
            check_png("run2", png2, s2)
            check_wav("run2", candidates2, wav_before2, s2)
            check_sqlite_consistency("run2", db, s2)

            delta = s2["rows"] - s1["rows"]
            check("run2 rows never shrink", delta >= 0,
                  f"rows {s1['rows']} -> {s2['rows']}")
            if s2["added_int"] is not None and 0 <= s2["added_int"] <= 10:
                if s2["added_raw"].strip("'\"").lower() in ("true", "yes"):
                    check("run2 added=true means rows grew", delta >= 1,
                          f"delta={delta}")
                else:
                    check("run2 rows grow by exactly printed added",
                          delta == s2["added_int"],
                          f"rows {s1['rows']} -> {s2['rows']} "
                          f"(delta {delta}) but added={s2['added_raw']}")
            else:
                note(f"run2 added={s2['added_raw']!r} is not a small "
                     f"count; exact-delta check skipped, delta={delta}")
            if delta == 0:
                check("run2 idempotent total unchanged",
                      s2["total_cents"] == s1["total_cents"],
                      f"total_cents {s1['total_cents']} -> "
                      f"{s2['total_cents']} with no new rows")
            note(f"run2 delta_rows={delta} "
                 f"total_cents {s1['total_cents']} -> {s2['total_cents']} "
                 f"hash {s1['hash']} -> {s2['hash']} "
                 f"({'changed' if s1['hash'] != s2['hash'] else 'same'})")

            # ---- invalid mode via nod3.py run -----------------------
            proc, _ = run_cmd(
                "invalid-run",
                [sys.executable, NOD3, "run", "examples/app/ledger.n3",
                 "bogus-mode", (tmp / "invalid.db").relative_to(ROOT),
                 (tmp / "invalid.png").relative_to(ROOT)],
                cwd=ROOT, timeout=INVALID_TIMEOUT, env=headless_env())
            check("invalid mode (nod3.py run) exits nonzero",
                  proc.returncode != 0, tail(proc))
            note("invalid mode (nod3.py run) rc="
                 f"{proc.returncode} output: "
                 f"{(proc.stdout + proc.stderr).strip()[:300]!r}")

            # ---- standalone executable ------------------------------
            exe = sys_tmp / "bin" / ("ledger.exe" if os.name == "nt"
                                 else "ledger")
            exe.parent.mkdir(parents=True)
            proc, build_ms = run_cmd(
                "build",
                [sys.executable, NOD3, "build", "examples/app/ledger.n3",
                 "-o", exe],
                cwd=ROOT, timeout=BUILD_TIMEOUT, env=headless_env())
            check("build exit 0", proc.returncode == 0, tail(proc))
            check("standalone exe exists", exe.is_file(), str(exe))
            exe_bytes = exe.stat().st_size
            check("standalone exe non-empty", exe_bytes > 0,
                  f"{exe} is {exe_bytes} bytes")
            if os.name != "nt":
                check("standalone exe is executable",
                      os.access(exe, os.X_OK), str(exe))
            note(f"build elapsed {build_ms} ms, exe {exe_bytes} bytes")

            exe_dir = sys_tmp / "exe-run"
            exe_dir.mkdir()
            exe_db = exe_dir / "ledger.db"
            exe_png = exe_dir / "shot.png"
            exe_candidates = wav_candidates(exe_png, exe_db, exe_dir)
            exe_wav_before = snapshot(exe_candidates)
            proc, exe_ms = run_cmd(
                "exe-headless",
                [exe, "headless", exe_db.name, exe_png.name],
                cwd=exe_dir, timeout=EXE_TIMEOUT,
                env=headless_env(drop_nod3_home=True))
            check("standalone exe headless exit 0 (tmp cwd, no NOD3_HOME)",
                  proc.returncode == 0, tail(proc))
            note(f"standalone exe headless elapsed {exe_ms} ms")
            s3 = parse_summary("exe", proc.stdout)
            check("exe fresh DB seeded (rows > 0)", s3["rows"] > 0,
                  f"rows={s3['rows']}")
            check_png("exe", exe_png, s3)
            check_wav("exe", exe_candidates, exe_wav_before, s3)
            check_sqlite_consistency("exe", exe_db, s3)

            # ---- invalid mode via standalone exe --------------------
            proc, _ = run_cmd(
                "invalid-exe",
                [exe, "bogus-mode", "invalid.db", "invalid.png"],
                cwd=exe_dir, timeout=INVALID_TIMEOUT,
                env=headless_env(drop_nod3_home=True))
            check("invalid mode (standalone exe) exits nonzero",
                  proc.returncode != 0, tail(proc))
            note("invalid mode (standalone exe) rc="
                 f"{proc.returncode} output: "
                 f"{(proc.stdout + proc.stderr).strip()[:300]!r}")

            # ---- app audit regressions (2026-12-14) -----------------
            # Unwritable PNG: preflight fails before the scripted
            # insert, so the fresh DB holds only the 23 seed rows.
            proc, _ = run_cmd(
                "unwritable-png",
                [exe, "headless", "nodir.db", "missing/out.png"],
                cwd=exe_dir, timeout=EXE_TIMEOUT,
                env=headless_env(drop_nod3_home=True))
            check("unwritable png exits nonzero",
                  proc.returncode != 0, tail(proc))
            con = sqlite3.connect(exe_dir / "nodir.db")
            nodir_rows = con.execute(
                "SELECT COUNT(*) FROM transactions").fetchone()[0]
            con.close()
            check("unwritable png inserted no row", nodir_rows == 23,
                  f"rows={nodir_rows}")
            # Invalid stored day is a defined error, never copied
            # into new entries.
            bad_db = exe_dir / "badday.db"
            con = sqlite3.connect(bad_db)
            con.execute(
                "CREATE TABLE transactions(id INTEGER PRIMARY KEY,"
                " day TEXT NOT NULL, category TEXT NOT NULL,"
                " note TEXT NOT NULL, cents INTEGER NOT NULL)")
            con.execute(
                "INSERT INTO transactions(day,category,note,cents)"
                " VALUES('9999-99-99','FOOD','x',-100)")
            con.commit(); con.close()
            proc, _ = run_cmd(
                "invalid-day",
                [exe, "headless", "badday.db", "badday.png"],
                cwd=exe_dir, timeout=EXE_TIMEOUT,
                env=headless_env(drop_nod3_home=True))
            check("invalid day exits nonzero",
                  proc.returncode != 0 and "invalid_db_row" in proc.stdout
                  and ":day" in proc.stdout, tail(proc))
            # Symlink alias: png resolving to the DB itself is
            # refused and the database is not overwritten.
            if os.name != "nt":
                real_db = exe_dir / "real.db"
                for link in ("link.db", "link.png"):
                    try:
                        (exe_dir / link).symlink_to(real_db.name)
                    except OSError:
                        pass
                if (exe_dir / "link.png").is_symlink():
                    proc, _ = run_cmd(
                        "symlink-collision",
                        [exe, "headless", "link.db", "link.png"],
                        cwd=exe_dir, timeout=EXE_TIMEOUT,
                        env=headless_env(drop_nod3_home=True))
                    check("symlink png==db refused",
                          proc.returncode == 2, tail(proc))
                    check("symlink target still SQLite",
                          real_db.read_bytes()[:16]
                          == b"SQLite format 3\x00", str(real_db))
                else:
                    skip("symlink collision", "symlink creation failed")
            else:
                skip("symlink collision", "Windows symlink privileges")
            # Parallel first runs seed exactly once: 23 seed + 2
            # scripted adds = 25, never a double seed (48).
            race_db = exe_dir / "race.db"
            if race_db.exists():
                race_db.unlink()
            procs = [
                subprocess.Popen(
                    [str(exe), "headless", "race.db", f"race{i}.png"],
                    cwd=exe_dir, env=headless_env(drop_nod3_home=True),
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    text=True)
                for i in (1, 2)]
            race_out = [pr.communicate(timeout=EXE_TIMEOUT)[0]
                        for pr in procs]
            check("parallel first runs exit 0",
                  all(pr.returncode == 0 for pr in procs),
                  "\n".join(race_out))
            con = sqlite3.connect(race_db)
            race_rows = con.execute(
                "SELECT COUNT(*) FROM transactions").fetchone()[0]
            con.close()
            check("parallel seed exactly once", race_rows == 25,
                  f"rows={race_rows}")

            print(f"app_ledger: PASS {CHECKS} checks, {SKIPS} skips, "
                  f"backend={s1['backend']} rows={s1['rows']} "
                  f"total_cents={s1['total_cents']} added={s1['added_raw']} "
                  f"hash={s1['hash']} png_bytes={png1_bytes} "
                  f"wav={'present' if wav1 else 'absent'} "
                  f"run2_rows={s2['rows']} exe_bytes={exe_bytes} "
                  f"exe_headless_ms={exe_ms}")
    finally:
        for path in repo_wavs:
            if repo_wav_before.get(str(path)) is None and path.exists():
                path.unlink()
                note(f"cleaned up {path} created during test")


if __name__ == "__main__":
    main()
