#!/usr/bin/env python3
"""logvault, Python equivalent of logvault.n3 (same CLI, same
stdout, same files). Written to be compared, not to be idiomatic
argparse: the spec tables below mirror std/cli's cli_spec so help
and error codes match byte for byte. The path guard is hand-rolled
here; in NOD3 it is the one-line capability declaration.
"""
import json
import os
import sys
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

LEVELS = ("DEBUG", "INFO", "WARN", "ERROR")


def fnv1a32(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) % 4294967296
    return h


def guard(path: str) -> str | None:
    """Mirror NOD3 capability root '.': relative, no '..' escape."""
    parts = Path(path).parts
    if os.path.isabs(path) or ".." in parts:
        return "capability_denied"
    return None


def log_files(directory: str):
    err = guard(directory)
    if err:
        return None, err
    try:
        names = sorted(p.name for p in Path(directory).glob("*.log")
                       if p.is_file())
    except OSError:
        return None, "not_found"
    if not Path(directory).is_dir():
        return None, "not_found"
    return names, None


def read_text(path: str):
    err = guard(path)
    if err:
        return None, err
    try:
        return Path(path).read_bytes().decode("utf-8", "replace"), None
    except FileNotFoundError:
        return None, "not_found"
    except OSError:
        return None, "io_error"


def write_atomic(path: str, text: str):
    err = guard(path)
    if err:
        return err
    tmp = path + ".tmp"
    try:
        Path(tmp).write_text(text)
        os.replace(tmp, path)
    except OSError:
        return "io_error"
    return None


def scan(directory: str, top: int):
    names, err = log_files(directory)
    if err:
        return None, err
    levels = {k: 0 for k in LEVELS}
    services, errors = {}, {}
    lines_total = malformed = 0
    first = last = ""
    for name in names:
        content, err = read_text(os.path.join(directory, name)
                                 if directory != "." else name)
        if err:
            return None, err
        for line in content.splitlines():
            if not line.strip():
                continue
            lines_total += 1
            parts = line.split()
            if len(parts) < 4 or parts[1] not in levels:
                malformed += 1
                continue
            levels[parts[1]] += 1
            services[parts[2]] = services.get(parts[2], 0) + 1
            first = parts[0] if not first or parts[0] < first else first
            last = max(last, parts[0])
            if parts[1] == "ERROR":
                msg = " ".join(parts[3:])
                errors[msg] = errors.get(msg, 0) + 1
    top_errors = [{"message": m, "count": c} for m, c in
                  sorted(errors.items(), key=lambda kv: (-kv[1], kv[0]))
                  [:top]]
    report = {
        "files": len(names), "lines": lines_total,
        "malformed": malformed, "levels": levels,
        "services": {k: services[k] for k in sorted(services)},
        "first": first, "last": last,
        "error_rate_permille": (levels["ERROR"] * 1000 // lines_total
                                if lines_total else 0),
        "top_errors": top_errors,
    }
    return report, None


def summary(report: dict) -> list[str]:
    lv = report["levels"]
    out = [f"files={report['files']} lines={report['lines']} "
           f"malformed={report['malformed']}",
           f"levels DEBUG={lv['DEBUG']} INFO={lv['INFO']} "
           f"WARN={lv['WARN']} ERROR={lv['ERROR']}"]
    svc = [f"{k}={v}" for k, v in report["services"].items()]
    out.append("services " + (",".join(svc) if svc else "none"))
    out.append(f"window {report['first']}..{report['last']}"
               if report["first"] else "window none")
    out.append(f"error_rate_permille={report['error_rate_permille']}")
    out.append("top_errors:")
    if not report["top_errors"]:
        out.append("  none")
    out += [f"  {e['count']} {e['message']}"
            for e in report["top_errors"]]
    return out


def manifest_entries(dest: str) -> dict:
    text, err = read_text(os.path.join(dest, "manifest.json"))
    if err:
        return {}
    try:
        data = json.loads(text)
        return {e["name"]: e for e in data["files"]}
    except (ValueError, KeyError, TypeError):
        return {}


def backup(directory: str, dest: str, dry_run: bool):
    names, err = log_files(directory)
    if err:
        return None, err
    if guard(dest):
        return None, "capability_denied"
    if not dry_run:
        Path(dest).mkdir(parents=True, exist_ok=True)
    previous = manifest_entries(dest)
    entries, copied, skipped = [], 0, 0
    for name in names:
        content, err = read_text(os.path.join(directory, name)
                                 if directory != "." else name)
        if err:
            return None, err
        entry = {"name": name, "size": len(content.encode()),
                 "fnv1a32": fnv1a32(content.encode())}
        entries.append(entry)
        # Same skip rule as core.n3: manifest match + .bak exists;
        # full .bak hashing is verify's job.
        old = previous.get(name)
        unchanged = bool(old and old["size"] == entry["size"]
                         and old["fnv1a32"] == entry["fnv1a32"]
                         and Path(dest, name + ".bak").is_file())
        if unchanged:
            skipped += 1
        else:
            copied += 1
            if not dry_run:
                err = write_atomic(os.path.join(dest, name + ".bak"),
                                   content)
                if err:
                    return None, err
    if not dry_run:
        err = write_atomic(os.path.join(dest, "manifest.json"),
                           json.dumps({"files": entries},
                                      separators=(",", ":")) + "\n")
        if err:
            return None, err
    return {"copied": copied, "skipped": skipped, "files": entries}, None


def verify(dest: str):
    text, err = read_text(os.path.join(dest, "manifest.json"))
    if err:
        return None, err
    try:
        entries = json.loads(text)["files"]
    except (ValueError, KeyError, TypeError):
        return None, "invalid_json"
    ok, bad = 0, []
    for entry in entries:
        bak, bak_err = read_text(os.path.join(dest, entry["name"] + ".bak"))
        good = not bak_err and len(bak.encode()) == entry["size"] \
            and fnv1a32(bak.encode()) == entry["fnv1a32"]
        if good:
            ok += 1
        else:
            bad.append(entry["name"])
    return {"ok": ok, "bad": bad}, None


def read_report(path: str):
    text, err = read_text(path)
    if err:
        return None, err
    try:
        return json.loads(text), None
    except ValueError:
        return None, "invalid_json"


def cmd_scan(opts):
    report, err = scan(opts["dir"], opts["top"])
    if err:
        print(f"error scan_failed:{err}")
        return 1
    parent = os.path.dirname(opts["out"])
    if guard(opts["out"]):
        print("error write_failed:capability_denied")
        return 1
    if parent:
        Path(parent).mkdir(parents=True, exist_ok=True)
    err = write_atomic(opts["out"],
                       json.dumps(report, separators=(",", ":")) + "\n")
    if err:
        print(f"error write_failed:{err}")
        return 1
    print("\n".join(summary(report)))
    print(f"report {opts['out']}")
    return 0


def cmd_backup(opts):
    done, err = backup(opts["dir"], opts["dest"], opts["dry-run"])
    if err:
        print(f"error backup_failed:{err}")
        return 1
    verb = "would_copy" if opts["dry-run"] else "copied"
    print(f"{verb}={done['copied']} skipped={done['skipped']} "
          f"files={len(done['files'])}")
    return 0


def cmd_verify(opts):
    done, err = verify(opts["dest"])
    if err:
        print(f"error verify_failed:{err}")
        return 1
    print(f"ok={done['ok']} bad={len(done['bad'])}")
    for name in done["bad"]:
        print(f"bad {name}")
    return 1 if done["bad"] else 0


def cmd_report(opts):
    report, err = read_report(opts["in"])
    if err:
        print(f"error report_failed:{err}")
        return 1
    print("\n".join(summary(report)))
    return 0


def cmd_serve(opts):
    report, err = read_report(opts["report"])
    if err:
        print(f"error report_failed:{err}")
        return 1
    text = "\n".join(summary(report))
    state = {"served": 0, "errors": 0}

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.path == "/":
                body = ("<h1>logvault</h1><pre>"
                        + text.replace("&", "&amp;")
                              .replace("<", "&lt;")
                              .replace(">", "&gt;")
                        + "</pre>").encode()
                status, ctype = 200, "text/html"
            elif self.path == "/api/report":
                body = json.dumps(report,
                                  separators=(",", ":")).encode()
                status, ctype = 200, "application/json"
            elif self.path == "/health":
                body, status, ctype = b"ok", 200, "text/plain"
            else:
                body, status, ctype = b"not found", 404, "text/plain"
            state["served"] += 1
            if status >= 400:
                state["errors"] += 1
            self.send_response(status)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    server = HTTPServer(("127.0.0.1", opts["port"]), Handler)
    print(f"listening {opts['port']}", flush=True)
    while opts["max"] == 0 or state["served"] < opts["max"]:
        server.handle_request()
    print(f"served={state['served']} errors={state['errors']}")
    return 0


# --- cli_spec / cli_main mirror -------------------------------------
COMMANDS = [
    ("scan", [["dir", "str", "logs", "directory with .log files"],
              ["out", "str", "out/report.json", "JSON report path"],
              ["top", "int", 5, "top error messages to keep", 1]],
     cmd_scan),
    ("backup", [["dir", "str", "logs", "directory with .log files"],
                ["dest", "str", "backup", "backup directory"],
                ["dry-run", "flag", False,
                 "report only, write nothing"]],
     cmd_backup),
    ("verify", [["dest", "str", "backup", "backup directory"]],
     cmd_verify),
    ("report", [["in", "str", "out/report.json", "JSON report path"]],
     cmd_report),
    ("serve", [["port", "int", 8765, "port to listen on", 1],
               ["max", "int", 0, "requests to serve, 0 = forever", 0],
               ["report", "str", "out/report.json", "JSON report path"]],
     cmd_serve),
]


def usage(prog: str, spec: list) -> str:
    values = [e for e in spec if e[1] != "flag"]
    flags = [e for e in spec if e[1] == "flag"]
    width = max([len(e[0]) + 8 for e in values]
                + [len(e[0]) + 2 for e in flags] + [0])
    lines = [f"Usage: {prog} [options]"]
    for e in values:
        left = f"--{e[0]} <value>"
        lines.append("  " + left + " " * (width - len(left))
                     + "  " + e[3])
    for e in flags:
        left = f"--{e[0]}"
        lines.append("  " + left + " " * (width - len(left))
                     + "  " + e[3])
    return "\n".join(lines)


def parse(argv: list, spec: list):
    """Returns (opts, error_code). Mirrors cli_parse + cli_spec."""
    by_name = {e[0]: e for e in spec}
    raw, flags, positional = {}, set(), []
    i = 0
    while i < len(argv):
        arg = argv[i]
        if arg == "--":
            positional += argv[i + 1:]
            break
        if len(arg) < 3 or not arg.startswith("--"):
            positional.append(arg)
            i += 1
            continue
        name, eq, value = arg[2:].partition("=")
        if name not in by_name:
            return None, f"unknown_option:--{name}"
        if by_name[name][1] == "flag":
            if eq:
                return None, f"unexpected_value:--{name}"
            flags.add(name)
            i += 1
        elif eq:
            raw[name] = value
            i += 1
        elif i + 1 < len(argv):
            raw[name] = argv[i + 1]
            i += 2
        else:
            return None, f"missing_value:--{name}"
    opts = {}
    for entry in spec:
        name, kind, default = entry[0], entry[1], entry[2]
        if kind == "flag":
            opts[name] = name in flags
        elif name in raw:
            value = raw[name]
            if kind == "int":
                try:
                    value = int(value.strip())
                except ValueError:
                    return None, f"invalid_value:--{name}"
            if len(entry) == 5 and value < entry[4]:
                return None, f"invalid_value:--{name}"
            opts[name] = value
        elif default is None:
            return None, f"missing_option:--{name}"
        else:
            opts[name] = default
    opts["positional"] = positional
    return opts, None


def main(argv: list) -> int:
    if not argv or argv[0] in ("help", "-h", "--help"):
        names = "|".join(c[0] for c in COMMANDS)
        print(f"usage: logvault <{names}|help> [options]")
        for name, spec, _ in COMMANDS:
            print(usage(f"logvault {name}", spec))
        return 0
    for name, spec, handler in COMMANDS:
        if argv[0] == name:
            rest = argv[1:]
            if rest and rest[0] in ("-h", "--help"):
                print(usage(f"logvault {name}", spec))
                return 0
            opts, err = parse(rest, spec)
            if err:
                print(f"error: {err}")
                return 2
            return handler(opts)
    print(f"error: unknown command: {argv[0]}")
    return 2


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
