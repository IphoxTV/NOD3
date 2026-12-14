#!/usr/bin/env python3
"""Supervising runner for unsupervised NOD3 agent programs.

    python tools/nod3_agent.py run --workdir DIR --snapshot snap.json prog.n3 [-- args...]
    python tools/nod3_agent.py replay snap.json
    python tools/nod3_agent.py repair prog.n3 --out fixed.n3

run:    builds the program (compiler, no quotas), then executes it
        in DIR under OS quotas derived from its intent declaration
        (CPU seconds, address space, file size, open files; POSIX
        rlimits) with a scrubbed environment (only NOD3_AUDIT_FILE
        plus explicit --env KEY=VALUE) and a wall-clock timeout.
        Records initial file contents (small files, base64), stdout,
        exit code, audit events and final file hashes into snap.json.
        Quota flags: --cpu-seconds/--memory-mb/--file-mb/--wall-seconds
        override the intent-derived defaults.
replay: recreates the initial tree in a fresh temp dir, reruns, and
        compares stdout/exit/audit/final hashes. Any mismatch is a
        defined divergence report, exit 1. The HTTP fixture (or any
        external service) is the caller's job: pass the same args.
repair: mechanical LLM repair loop over --check errors carrying a
        repair:{...} suffix (add_capability, remove_capability,
add_capability_root, add_declaration,
        add_intent_host, replace_call, replace_token, insert_before,
        make_mutable, write; hint/move_path_under_root are reported
        as hint_only, not guessed). Up to 64 rounds, cycle-detected. Line-scoped edits use the error's line:col.
        Prints each round; exit 0 when --check passes.
"""
import argparse, base64, hashlib, json, math, os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MAX_SNAPSHOT_FILE = 1_000_000


def tree_state(workdir: Path):
    files = {}
    # Never follow symlinks: a link inside the workdir must not
    # pull outside file contents into the snapshot (or make the
    # final-state hash describe files the agent never owned).
    for path in sorted(workdir.rglob("*")):
        if path.is_symlink():
            continue
        if path.is_file():
            data = path.read_bytes()
            files[str(path.relative_to(workdir))] = {
                "sha256": hashlib.sha256(data).hexdigest(),
                "bytes": len(data),
                "content_b64": base64.b64encode(data).decode()
                if len(data) <= MAX_SNAPSHOT_FILE else None,
            }
    return files


def intent_quotas(prog: Path, overrides=None):
    """OS quotas from the intent declaration (defaults = compiler
    defaults), overridable per run. memory-mb adds runtime headroom
    over the managed-heap budget: RLIMIT_AS counts shared libraries
    and the C runtime, not just NOD3 allocations."""
    quotas = {"time_ms": 10000, "memory_kb": 32768}
    try:
        text = prog.read_text(encoding="utf-8", errors="replace")
    except OSError:
        text = ""
    m = re.search(r"intent\s+agent([^;]*);", text)
    if m:
        for key in quotas:
            hit = re.search(rf"\b{key}\s+(\d+)", m.group(1))
            if hit:
                quotas[key] = int(hit.group(1))
    result = {
        "cpu_seconds": max(1, math.ceil(quotas["time_ms"] / 1000) + 1),
        "memory_mb": quotas["memory_kb"] // 1024 + 128,
        "file_mb": 16,
        "wall_seconds": quotas["time_ms"] / 1000 + 10,
    }
    for key, value in (overrides or {}).items():
        if value is not None:
            result[key] = value
    # Bounds: snapshot quotas are untrusted input on replay; a
    # negative wall_seconds crashed subprocess, a huge one removed
    # the timeout the supervisor exists to enforce.
    bounds = {"cpu_seconds": (1, 3600), "memory_mb": (16, 65536),
              "file_mb": (1, 1024), "wall_seconds": (1, 3600)}
    for key, (lo, hi) in bounds.items():
        try:
            value = float(result[key])
        except (TypeError, ValueError):
            value = lo
        if not math.isfinite(value):
            value = lo
        result[key] = min(hi, max(lo, value))
        if key != "wall_seconds":
            result[key] = int(result[key])
    return result


def _apply_quotas(quotas):
    def apply():
        try:
            import resource
            resource.setrlimit(resource.RLIMIT_CPU,
                               (quotas["cpu_seconds"],
                                quotas["cpu_seconds"] + 1))
            mem = int(quotas["memory_mb"]) * 1024 * 1024
            resource.setrlimit(resource.RLIMIT_AS, (mem, mem))
            fsize = int(quotas["file_mb"]) * 1024 * 1024
            resource.setrlimit(resource.RLIMIT_FSIZE, (fsize, fsize))
            resource.setrlimit(resource.RLIMIT_NOFILE, (64, 64))
            resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        except Exception:
            pass  # non-POSIX: intent budgets still apply in-runtime
    return apply


def run_program(prog: Path, workdir: Path, args, audit: Path,
                overrides=None, extra_env=None):
    # Build first, without quotas (the C compiler is not the agent
    # program and must not inherit its limits or scrubbed env).
    build_env = dict(os.environ, NOD3_HOME=str(ROOT))
    build = subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "build",
         str(prog)],
        cwd=workdir, env=build_env, capture_output=True, text=True,
        timeout=300)
    if build.returncode != 0:
        build.stdout = "".join(
            line for line in build.stdout.splitlines(keepends=True)
            if not line.startswith("[NOD3 General]"))
        return build
    exe = ROOT / "build_general" / (prog.stem +
                                    (".exe" if os.name == "nt" else ""))
    quotas = intent_quotas(prog, overrides)
    # Default-deny environment: the program sees no host variables
    # unless the supervisor explicitly passes --env KEY=VALUE.
    env = {"NOD3_AUDIT_FILE": str(audit)}
    for item in extra_env or []:
        if "=" in item:
            key, value = item.split("=", 1)
            env[key] = value
    try:
        proc = subprocess.run(
            [str(exe), *args], cwd=workdir, env=env,
            capture_output=True, text=True,
            timeout=quotas["wall_seconds"],
            preexec_fn=_apply_quotas(quotas) if os.name == "posix"
            else None)
    except subprocess.TimeoutExpired as exc:
        class TimedOut:
            returncode = 124
            stdout = (exc.stdout or b"").decode() \
                if isinstance(exc.stdout, bytes) else (exc.stdout or "")
            stderr = "agent wall-clock quota exceeded"
        return TimedOut()
    return proc


def cmd_run(ns):
    prog = Path(ns.prog).resolve()
    workdir = Path(ns.workdir).resolve()
    workdir.mkdir(parents=True, exist_ok=True)
    args = ns.args[1:] if ns.args[:1] == ["--"] else ns.args
    initial = tree_state(workdir)
    initial_dirs = sorted(str(d.relative_to(workdir))
                          for d in workdir.rglob("*")
                          if d.is_dir() and not d.is_symlink())
    audit = workdir / ".nod3-audit.jsonl"
    if audit.exists():
        audit.unlink()
    overrides = {"cpu_seconds": ns.cpu_seconds,
                 "memory_mb": ns.memory_mb, "file_mb": ns.file_mb,
                 "wall_seconds": ns.wall_seconds}
    proc = run_program(prog, workdir, args, audit, overrides, ns.env)
    audit_lines = []
    if audit.exists():
        audit_lines = [json.loads(l) for l in
                       audit.read_text().splitlines() if l.strip()]
        audit.unlink()
    final = {k: {"sha256": v["sha256"], "bytes": v["bytes"]}
             for k, v in tree_state(workdir).items()}
    snap = {
        "program": str(prog), "args": args,
        "quotas": intent_quotas(prog, overrides),
        "env_keys": sorted(k.split("=", 1)[0] for k in ns.env),
        "initial": initial, "initial_dirs": initial_dirs,
        "final": final,
        "stdout": proc.stdout, "exit": proc.returncode,
        "audit": audit_lines,
    }
    Path(ns.snapshot).write_text(json.dumps(snap, indent=1))
    sys.stdout.write(proc.stdout)
    print(f"agent run: exit={proc.returncode} audit_events={len(audit_lines)} "
          f"snapshot={ns.snapshot}", file=sys.stderr)
    return proc.returncode


def _safe_snapshot_rel(rel) -> bool:
    return (isinstance(rel, str) and rel and
            not rel.startswith(("/", "\\")) and
            ":" not in rel.split("/")[0] and
            all(part not in ("", ".", "..")
                for part in rel.replace("\\", "/").split("/")))


def cmd_replay(ns):
    snap = json.loads(Path(ns.snapshot).read_text())
    # Snapshot paths are untrusted: "../x" in initial/initial_dirs
    # wrote attacker-chosen bytes outside the replay temp dir.
    for rel in list(snap.get("initial_dirs", [])) + \
            list(snap.get("initial", {})):
        if not _safe_snapshot_rel(rel):
            print(json.dumps({"divergence": "unsafe_snapshot_path",
                              "file": rel}))
            return 1
    with tempfile.TemporaryDirectory() as tmp:
        workdir = Path(tmp)
        for rel in snap.get("initial_dirs", []):
            (workdir / rel).mkdir(parents=True, exist_ok=True)
        for rel, info in snap["initial"].items():
            if info["content_b64"] is None:
                print(json.dumps({"divergence": "initial_file_too_large",
                                  "file": rel}))
                return 1
            target = workdir / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(base64.b64decode(info["content_b64"]))
        audit = workdir / ".nod3-audit.jsonl"
        proc = run_program(Path(snap["program"]), workdir,
                           snap["args"], audit,
                           snap.get("quotas"))
        audit_lines = []
        if audit.exists():
            audit_lines = [json.loads(l) for l in
                           audit.read_text().splitlines() if l.strip()]
            audit.unlink()
        final = {k: {"sha256": v["sha256"], "bytes": v["bytes"]}
                 for k, v in tree_state(workdir).items()}
    def normalize_audit(events):
        # TCP chunk boundaries are transport nondeterminism, not
        # program divergence: collapse consecutive successful recvs.
        out = []
        for e in events:
            if (e.get("op") == "try_tcp_recv" and e.get("ok") and out
                    and out[-1].get("op") == "try_tcp_recv"
                    and out[-1].get("ok")):
                continue
            out.append({k: v for k, v in e.items() if k != "seq"})
        return out
    divergences = []
    if proc.stdout != snap["stdout"]:
        divergences.append({"field": "stdout", "expected": snap["stdout"],
                            "actual": proc.stdout})
    if proc.returncode != snap["exit"]:
        divergences.append({"field": "exit", "expected": snap["exit"],
                            "actual": proc.returncode})
    if normalize_audit(audit_lines) != normalize_audit(snap["audit"]):
        divergences.append({"field": "audit", "expected": snap["audit"],
                            "actual": audit_lines})
    if final != snap["final"]:
        divergences.append({"field": "final_files",
                            "expected": snap["final"], "actual": final})
    if divergences:
        print(json.dumps({"replay": "diverged",
                          "divergences": divergences}, indent=1))
        return 1
    print(json.dumps({"replay": "identical", "exit": proc.returncode,
                      "audit_events": len(audit_lines)}))
    return 0


def check(source: Path):
    env = dict(os.environ, NOD3_HOME=str(ROOT))
    return subprocess.run(
        [sys.executable, str(ROOT / "tools" / "nod3.py"), "check",
         str(source)], env=env, capture_output=True, text=True, timeout=60)


_CAP_NAMES = {"file_read", "file_write", "env", "process", "stdin",
              "network", "native", "graphics", "thread"}


def _mask_comments_strings(text: str) -> str:
    """Same-length copy with comment/string contents blanked, so a
    declaration search cannot match `// capabilities;` or a string
    literal (audit fresco: the repair loop edited the comment for
    11 rounds and never touched the real declaration)."""
    out, i, n = list(text), 0, len(text)
    while i < n:
        if text.startswith("//", i) or text[i] == "#":
            while i < n and text[i] != "\n":
                out[i] = " "; i += 1
        elif text[i] == '"':
            out[i] = " "; i += 1
            while i < n and text[i] not in '"\n':
                if text[i] == "\\" and i + 1 < n:
                    out[i] = out[i + 1] = " "; i += 2
                else:
                    out[i] = " "; i += 1
            if i < n and text[i] == '"':
                out[i] = " "; i += 1
        else:
            i += 1
    return "".join(out)


def _find_decl(text: str, keyword: str):
    """Match of `keyword ...;` outside comments/strings, or None.
    The match spans the original text (masking preserves offsets);
    group(1) is the masked body, for structure only."""
    return re.search(keyword + r"\b([^;]*);",
                     _mask_comments_strings(text))


def _cap_entries(text: str, m) -> list[str]:
    """Original capability entries of a decl match, split on commas
    that are outside string roots."""
    body = text[m.start():m.end()]
    body = body[len("capabilities"):].rstrip(";").strip()
    if not body:
        return []
    entries, cur, in_str = [], "", False
    for ch in body:
        if ch == '"':
            in_str = not in_str
        if ch == "," and not in_str:
            entries.append(cur.strip()); cur = ""
        else:
            cur += ch
    if cur.strip():
        entries.append(cur.strip())
    return entries


def _find_occurrence(text: str, find: str, line=None):
    """Offset of `find` as code, not inside a comment/string.

    The masked copy blanks comments/strings at identical offsets,
    so searching it cannot land inside a literal (the old plain
    search rewrote "sort(" inside a string, then the real call on
    the next round). A find that itself contains a quote (map-key
    repairs) cannot match the mask; search the original then.
    Prefer an occurrence on the error line; require identifier
    boundaries where find starts/ends with an identifier char."""
    hay = text if '"' in find else _mask_comments_strings(text)
    starts, at = [], hay.find(find)
    while at >= 0:
        before = hay[at - 1] if at else ""
        after = hay[at + len(find)] if at + len(find) < len(hay) else ""
        if not (find[:1].isalnum() or find[:1] == "_") or \
                not (before.isalnum() or before == "_"):
            if not (find[-1:].isalnum() or find[-1:] == "_") or \
                    not (after.isalnum() or after == "_"):
                starts.append(at)
        at = hay.find(find, at + 1)
    if not starts:
        return None
    if line:
        lines = text.splitlines(keepends=True)
        if 1 <= line <= len(lines):
            lo = sum(len(l) for l in lines[:line - 1])
            hi = lo + len(lines[line - 1])
            on_line = [s for s in starts if lo <= s < hi]
            if on_line:
                return on_line[0]
    return starts[0]


def _insert_decl(text: str, decl: str) -> str:
    """Insert a declaration after the import/intent block."""
    lines = text.splitlines(keepends=True)
    at = 0
    for i, ln in enumerate(lines):
        if ln.lstrip().startswith(("import ", "intent ")):
            at = i + 1
    lines.insert(at, decl + "\n")
    return "".join(lines)


def _literal_hosts(text: str) -> list[str]:
    """Literal hosts named by network calls in code (not in
    comments/strings), in source order. Used when the compiler
    reports add_intent_host without a host: agent coherence
    (network needs a host clause) fires before the literal-host
    check that would name it, but the host the author already
    wrote in the call is a transcription, not an invention."""
    masked = _mask_comments_strings(text)
    found = []
    for m in re.finditer(r"\btry_tcp_(?:connect|listen)\s*\(", masked):
        lit = re.match(r'\s*"([^"]+)"', text[m.end():])
        if lit:
            found.append((m.start(), lit.group(1)))
    for m in re.finditer(r"\btry_https_request\s*\(", masked):
        # host is arg 1: skip a literal or simple first argument
        lit = re.match(r'\s*(?:"[^"]*"|[A-Za-z_][A-Za-z0-9_]*)\s*,'
                       r'\s*"([^"]+)"', text[m.end():])
        if lit:
            found.append((m.start(), lit.group(1)))
    return [h for _at, h in sorted(found)]


def apply_repair(text: str, repair: dict, line=None, col=None):
    action = repair.get("action")
    if action in ("replace_call", "replace_token"):
        find, repl = repair["find"], repair["text"]
        at = _find_occurrence(text, find, line)
        if at is None:
            return None
        text = text[:at] + repl + text[at + len(find):]
        imp = repair.get("import")
        if imp and f'import "{imp}"' not in text:
            text = f'import "{imp}";\n' + text
        return text
    if action == "insert_before":
        if not line or not col:
            return None
        lines = text.splitlines(keepends=True)
        if not (1 <= line <= len(lines)):
            return None
        # The compiler column is a byte offset; Python indexes
        # characters. With a multibyte character before the
        # insertion point the naive index landed inside the next
        # token and the loop inserted ';' forever.
        raw = lines[line - 1].encode("utf-8")[:max(0, col - 1)]
        at = len(raw.decode("utf-8", errors="ignore"))
        lines[line - 1] = (lines[line - 1][:at] + repair["text"] +
                           lines[line - 1][at:])
        return "".join(lines)
    if action == "make_mutable":
        # The binding to mutate is the nearest `let name` before
        # the assignment error, in code (not a comment/string and
        # not an earlier function's same-named local, which the
        # old first-match search rewrote gratuitously).
        masked = _mask_comments_strings(text)
        matches = list(re.finditer(
            r"\blet(\s+" + re.escape(repair["name"]) + r"\b)", masked))
        if not matches:
            return None
        chosen = matches[0]
        if line:
            lines = text.splitlines(keepends=True)
            if 1 <= line <= len(lines):
                err_at = sum(len(l) for l in lines[:line])
                before = [m for m in matches if m.start() < err_at]
                if before:
                    chosen = before[-1]
        return text[:chosen.start()] + "var" + text[chosen.start() + 3:]
    if action == "write":
        # e.g. malformed `intent;` -> `intent agent;`: replace the
        # existing declaration the error points at. Only the exact
        # declaration the compiler emits may be written.
        decl = repair.get("text", "")
        if decl != "intent agent;":
            return None
        m = _find_decl(text, "intent")
        if not m:
            return _insert_decl(text, decl)
        return text[:m.start()] + decl + text[m.end():]
    if action == "add_capability":
        cap = repair.get("capability")
        if cap not in _CAP_NAMES:
            return None
        roots = {"file_read": 'file_read "."', "file_write": 'file_write "."'}
        m = _find_decl(text, "capabilities")
        if not m:
            # Legacy program (graphics/thread/native are never
            # covered by legacy full access): create the
            # declaration instead of giving up.
            return _insert_decl(
                text, f"capabilities {roots.get(cap, cap)};")
        entries = _cap_entries(text, m)
        if any(e.split()[0] == cap for e in entries):
            return None
        entries.append(roots.get(cap, cap))
        return (text[:m.start()] + "capabilities "
                + ", ".join(entries) + ";" + text[m.end():])
    if action == "remove_capability":
        # intent agent refuses native/graphics/process/thread; the
        # compiler names the refused set, remove what is present.
        refused = {c for c in str(repair.get("capability", "")).split("|")
                   if c in _CAP_NAMES}
        m = _find_decl(text, "capabilities")
        if not m or not refused:
            return None
        entries = _cap_entries(text, m)
        kept = [e for e in entries if e.split()[0] not in refused]
        if len(kept) == len(entries):
            return None
        decl = "capabilities" + (" " + ", ".join(kept) if kept else "") + ";"
        return text[:m.start()] + decl + text[m.end():]
    if action == "add_capability_root":
        # Agent mode refuses rootless file access; root it at "."
        # (same default add_capability uses -- the author narrows it).
        m = _find_decl(text, "capabilities")
        if not m:
            return None
        entries, changed = [], False
        for e in _cap_entries(text, m):
            if e in ("file_read", "file_write"):
                entries.append(e + ' "."'); changed = True
            else:
                entries.append(e)
        if not changed:
            return None
        return (text[:m.start()] + "capabilities "
                + ", ".join(entries) + ";" + text[m.end():])
    if action == "add_declaration":
        decl = repair["text"]
        if decl == "capabilities;" and _find_decl(text, "capabilities"):
            return None  # already declared: never duplicate it
        return _insert_decl(text, decl)
    if action == "add_intent_host":
        host = repair.get("host", "")
        m = _find_decl(text, r"intent\s+agent")
        if not m:
            return None
        if not host:
            # Coherence error without a named host: transcribe the
            # first literal host the program itself calls that is
            # not allowlisted yet. A dynamic host names nothing to
            # transcribe -- refuse rather than invent an allowlist.
            declared = set(re.findall(r'\bhost\s+"([^"]+)"',
                                      text[m.start():m.end()]))
            host = next((h for h in _literal_hosts(text)
                         if h not in declared), "")
        # A host is interpolated into source: only hostname/IP
        # characters may pass, never a quote or statement break.
        if not re.fullmatch(r"[A-Za-z0-9._:-]{1,125}", host or ""):
            return None
        body = text[m.start():m.end()].rstrip(";").rstrip()
        return text[:m.start()] + f'{body}, host "{host}";' + text[m.end():]
    return None


def cmd_repair(ns):
    source = Path(ns.prog)
    text = source.read_text()
    rounds = 0
    # Check a sibling copy: a temp-dir copy breaks relative imports
    # (`import "lib.n3"`), so every repair round failed on the import
    # instead of the real error. Fall back to a temp dir only when
    # the source directory is not writable.
    sibling = None
    try:
        import secrets as _secrets
        for _ in range(16):
            cand = source.parent / f".nod3repair-{_secrets.token_hex(8)}.n3"
            try:
                fd = os.open(cand, os.O_CREAT | os.O_EXCL | os.O_WRONLY,
                             0o600)
            except FileExistsError:
                continue
            os.close(fd)
            sibling = cand
            break
    except OSError:
        sibling = None
    tmp_ctx = tempfile.TemporaryDirectory()
    tmp = tmp_ctx.__enter__()
    work = sibling if sibling is not None else Path(tmp) / "prog.n3"
    seen_texts = {text}
    try:
        # 64 rounds: a program with many injected errors of the
        # same class (15 alias calls) needs one round per site;
        # cycle detection, not a low limit, stops non-progress.
        while rounds <= 64:
            work.write_text(text)
            proc = check(work)
            if proc.returncode == 0:
                Path(ns.out).write_text(text)
                print(json.dumps({"repair": "check_passed",
                                  "rounds": rounds, "out": ns.out}))
                return 0
            err = proc.stderr + proc.stdout
            at = err.find("repair:{")
            if at < 0:
                print(json.dumps({"repair": "no_mechanical_repair",
                                  "rounds": rounds, "error": err.strip()}))
                return 1
            try:
                # raw_decode, not a regex: hint text may contain
                # braces (map literals) that end a non-greedy
                # match early and made the repair unparseable.
                repair, _end = json.JSONDecoder().raw_decode(
                    err[at + len("repair:"):])
                if not isinstance(repair, dict):
                    raise json.JSONDecodeError("not an object", err, at)
            except json.JSONDecodeError:
                print(json.dumps({"repair": "unparseable_repair",
                                  "rounds": rounds, "error": err.strip()}))
                return 1
            if repair.get("action") in ("hint", "move_path_under_root"):
                # Reported, never guessed: a hint needs a human/LLM
                # decision, and moving a path under a root changes
                # what the program reads.
                print(json.dumps({"repair": "hint_only",
                                  "rounds": rounds, "action": repair,
                                  "error": err.strip()}))
                return 1
            pos = re.search(r":(\d+):(\d+):", err)
            new_text = apply_repair(
                text, repair,
                int(pos.group(1)) if pos else None,
                int(pos.group(2)) if pos else None)
            if new_text is None or new_text == text:
                print(json.dumps({"repair": "not_applicable",
                                  "rounds": rounds, "action": repair,
                                  "error": err.strip()}))
                return 1
            if new_text in seen_texts:
                # e.g. agent+thread: remove_capability then
                # add_capability thread, forever. That is not
                # mechanically repairable; say so in 2 rounds.
                print(json.dumps({"repair": "cycle_detected",
                                  "rounds": rounds,
                                  "last_action": repair,
                                  "error": err.strip()}))
                return 1
            seen_texts.add(new_text)
            print(f"round {rounds + 1}: applied {repair}", file=sys.stderr)
            text = new_text
            rounds += 1
        print(json.dumps({"repair": "round_limit", "rounds": rounds}))
        return 1
    finally:
        if sibling is not None:
            sibling.unlink(missing_ok=True)
        tmp_ctx.__exit__(None, None, None)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("prog"); r.add_argument("--workdir", required=True)
    r.add_argument("--snapshot", required=True)
    r.add_argument("--cpu-seconds", type=int)
    r.add_argument("--memory-mb", type=int)
    r.add_argument("--file-mb", type=int)
    r.add_argument("--wall-seconds", type=float)
    r.add_argument("--env", action="append", default=[],
                   help="KEY=VALUE passed to the program (repeatable); "
                        "default: no host environment at all")
    r.add_argument("args", nargs=argparse.REMAINDER)
    r.set_defaults(fn=cmd_run)
    rp = sub.add_parser("replay"); rp.add_argument("snapshot")
    rp.set_defaults(fn=cmd_replay)
    fx = sub.add_parser("repair"); fx.add_argument("prog")
    fx.add_argument("--out", required=True)
    fx.set_defaults(fn=cmd_repair)
    ns = ap.parse_args()
    return ns.fn(ns)


if __name__ == "__main__":
    raise SystemExit(main())
