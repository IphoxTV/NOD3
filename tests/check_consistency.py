#!/usr/bin/env python3
"""Anti-drift consistency gate (M6).

Verifies, with file:line diagnostics, that the three builtin lists
(General frontend, IR37 native lowering, LLM_SPEC.md) agree, that the
limits declared in docs/TARGETS.md match the code constants they cite, that
current-facing docs/help do not claim a wrong builtin count
(recounted M6: 36 names; M9 system builtins bring it to 50;
M10 network builtins bring it to 54; M13 binary-I/O and
TCP-server builtins bring it to 58; M13 blocco 3 numeric builtins
bring it to 72; M14 capability-pack builtins bring it to 79;
M14 Blocco B graphics builtins bring it to 84;
M14 Blocco C array builtins bring it to 90, SUPERARE blocco 5
binary-TCP builtins bring it to 92, thread-pack builtins
bring it to 99, try_gfx_clipboard brings it to 100), and that
source files cited in README/ROADMAP/TARGETS/BUILDING exist.

Historical reports (MACRO_A_*, PROJECT_CURRENT_STATUS, release gates)
intentionally keep their dated builtin accounting and are NOT checked:
history is not renumbered (see docs/TARGETS.md).

Generated paths cited in docs (build_general/, build/, *.exe, release
zips, gate receipt JSON) are reported as warnings, not failures: they
are build outputs, not source. Missing *source* citations fail.

Exit 0 = consistent. Exit 1 = at least one defined inconsistency.
"""
from __future__ import annotations

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
errors: list[str] = []
warnings: list[str] = []


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8", errors="replace")


def line_of(text: str, needle: str) -> int:
    idx = text.find(needle)
    return text.count("\n", 0, idx) + 1 if idx >= 0 else 1


def quoted(text: str) -> list[str]:
    return re.findall(r'"([a-z_][a-z0-9_]*)"', text)


# ---------------------------------------------------------------- builtins
def general_builtins() -> tuple[set[str], int]:
    src = read("src/nod3_general_frontend.h")
    m = re.search(r"gp_builtins\[\]=\{([^}]*)\}", src)
    if not m:
        errors.append("src/nod3_general_frontend.h:1: gp_builtins array not found")
        return set(), 1
    return set(quoted(m.group(1))), line_of(src, "gp_builtins[]")


def arity_builtins() -> set[str]:
    src = read("src/nod3_general_frontend.h")
    m = re.search(r"gp_check_builtin_arity.*?rules\[\]=\{(.*?)\n    \};", src, re.S)
    if not m:
        errors.append("src/nod3_general_frontend.h:1: arity rules table not found")
        return set()
    return set(re.findall(r'\{"([a-z_][a-z0-9_]*)",', m.group(1)))


def ir37_builtins() -> tuple[set[str], int]:
    src = read("src/nod3_ir37_control_core.h")
    m = re.search(r"n3ir38_builtin_name.*?names\[\]=\{(.*?)\};", src, re.S)
    if not m:
        errors.append("src/nod3_ir37_control_core.h:1: builtin names table not found")
        return set(), 1
    return set(quoted(m.group(1))), line_of(src, "n3ir38_builtin_name")


def spec_builtins() -> tuple[set[str], int]:
    spec = read("LLM_SPEC.md")
    start = spec.find("## Builtins")
    end = spec.find("## Standard library", start)
    if start < 0 or end < 0:
        errors.append("LLM_SPEC.md:1: Builtins section not found")
        return set(), 1
    section = spec[start:end]
    names: set[str] = set()
    for block in re.findall(r"```text\n(.*?)```", section, re.S):
        for line in block.splitlines():
            code = line.split("//")[0]
            names.update(re.findall(r"\b([a-z_][a-z0-9_]*)\(", code))
    return names, line_of(spec, "## Builtins")


def check_builtins() -> None:
    general, g_line = general_builtins()
    ir37, i_line = ir37_builtins()
    spec, s_line = spec_builtins()
    arity = arity_builtins()
    for label, names, where in (
        ("General gp_builtins", general, f"src/nod3_general_frontend.h:{g_line}"),
        ("IR37 builtin names", ir37, f"src/nod3_ir37_control_core.h:{i_line}"),
        ("LLM_SPEC builtins", spec, f"LLM_SPEC.md:{s_line}"),
        ("General arity rules", arity, "src/nod3_general_frontend.h (arity table)"),
    ):
        if len(names) != 100:
            errors.append(f"{where}: {label} has {len(names)} names, expected 100")
    for label, names, where in (
        ("IR37", ir37, f"src/nod3_ir37_control_core.h:{i_line}"),
        ("LLM_SPEC", spec, f"LLM_SPEC.md:{s_line}"),
        ("arity rules", arity, "src/nod3_general_frontend.h (arity table)"),
    ):
        if names != general:
            errors.append(
                f"{where}: {label} != General builtins; "
                f"missing={sorted(general - names)} extra={sorted(names - general)}"
            )
    grammar = set(re.findall(r'"([a-z_][a-z0-9_]*)"',
                             read("grammar/nod3_general.gbnf").split(
                                 "builtin-name ::=")[1].split("\n\n")[0]))
    if grammar != general:
        errors.append(
            f"grammar/nod3_general.gbnf: builtin-name != General builtins; "
            f"missing={sorted(general - grammar)} extra={sorted(grammar - general)}")
    check_enum_name_order()
    print(f"builtins: General={len(general)} IR37={len(ir37)} "
          f"LLM_SPEC={len(spec)} arity={len(arity)} grammar={len(grammar)} "
          f"(expected 100 each, identical sets)")


# Internal primitives: enum entries with no public name. Their slots in
# the names table are "" placeholders (or past its end, for the last
# three), and n3ir38_builtin_name maps them explicitly.
IR37_INTERNAL = {
    "N3B_FN_NEW": "__fn_new", "N3B_FN_ID": "__fn_id",
    "N3B_FN_ENV": "__fn_env", "N3B_CHECK": "__check",
    "N3B_CAP_CHECK": "__cap_check", "N3B_JSON_PARSE": "__json_parse",
    "N3B_HASH": "__hash", "N3B_JSON_WRITE": "__json_write",
    "N3B_UPPER": "__upper", "N3B_PARSE_INT_OR": "__parse_int_or",
    "N3B_CSV_NEXT": "__csv_next", "N3B_RASTER_SHADED": "__raster_shaded",
    "N3B_SORT_KEYED": "__sort_keyed",
    "N3B_STRLIST_OP": "__strlist_op",
}


def check_enum_name_order() -> None:
    """Enum order must match the names table position for position.

    The table is indexed by enum id (N3B_LIST=1 -> names[1]); a name
    inserted in the table without its enum entry (try_gfx_clipboard,
    2026-12-14) shifts every later id by one, so arr/thread builtins
    silently resolve to the wrong name on PE64. Set equality cannot
    see that; order can.
    """
    src = read("src/nod3_ir37_control_core.h")
    enum_m = re.search(r"enum \{N3B_LIST=1,(.*?)N3B_STRLIST_OP\};",
                       src, re.S)
    names_m = re.search(r"n3ir38_builtin_name.*?names\[\]=\{(.*?)\};",
                        src, re.S)
    if not enum_m or not names_m:
        errors.append("src/nod3_ir37_control_core.h:1: builtin enum or "
                      "names table not found for order check")
        return
    enum = ["N3B_LIST"] + re.findall(r"N3B_[A-Z0-9_]+", enum_m.group(1)) \
        + ["N3B_STRLIST_OP"]
    # Strip comments first: they contain quoted words that are not names.
    table_src = re.sub(r"/\*.*?\*/", "", names_m.group(1), flags=re.S)
    names = re.findall(r'"([a-z_][a-z0-9_]*)"', table_src)
    # names[0] is the "" placeholder for id 0; re-derive with empties.
    names = re.findall(r'"([a-z_][a-z0-9_]*)?"', table_src)
    if len(enum) != len(set(enum)):
        errors.append("src/nod3_ir37_control_core.h: duplicate enum entry "
                      "in builtin id enum")
    for idx, entry in enumerate(enum):
        bid = idx + 1  # N3B_LIST = 1
        internal = IR37_INTERNAL.get(entry)
        expected = internal or entry[len("N3B_"):].lower()
        if bid < len(names):
            slot = names[bid]
            want = "" if internal else expected
            if slot != want:
                errors.append(
                    f"src/nod3_ir37_control_core.h: builtin id {bid} "
                    f"({entry}) maps to names[{bid}]={slot!r}, expected "
                    f"{want!r}: enum/names order drift (missing enum "
                    f"entry shifts every later id)")
        elif not internal:
            errors.append(
                f"src/nod3_ir37_control_core.h: public builtin {entry} "
                f"(id {bid}) is past the names table ({len(names)} slots)")
    public = [e for e in enum if e not in IR37_INTERNAL]
    if len(public) != 100:
        errors.append(f"src/nod3_ir37_control_core.h: {len(public)} public "
                      f"builtin enum entries, expected 100")
    print(f"enum/names order: {len(enum)} enum entries vs {len(names)} "
          f"names slots, position-for-position")

# ------------------------------------------------------------------- limits
def define_int(rel: str, name: str) -> int | None:
    m = re.search(rf"#define {name} \(?(\d+)", read(rel))
    return int(m.group(1)) if m else None


def check_limits() -> None:
    targets = read("docs/TARGETS.md")
    checks: list[tuple[str, int | None, str]] = [
        ("GP_MAXFUNC", define_int("src/nod3_general_frontend.h", "GP_MAXFUNC"),
         r"\| Functions \| 1024 \| 1024"),
        ("GP_MAXARGS", define_int("src/nod3_general_frontend.h", "GP_MAXARGS"),
         r"\| Parameters per function \| 24 \| 24"),
        ("GP_MAXVAR", define_int("src/nod3_general_frontend.h", "GP_MAXVAR"),
         r"\| Locals per function \| 2048 slots \| 64 \|"),
        ("GP_MAXTYPE", define_int("src/nod3_general_frontend.h", "GP_MAXTYPE"),
         r"\| Record types × fields \| 256 × 24 \|"),
        ("GP_MAXGRAPH", define_int("src/nod3_general_frontend.h", "GP_MAXGRAPH"),
         r"\| Graph modules / nodes / inputs \| 12 modules \| 12 modules"),
        ("N3IR31_MAX_FUNCTIONS",
         define_int("src/nod3_ir37_control_core.h", "N3IR31_MAX_FUNCTIONS"),
         r"\| Functions \| 1024 \| 1024"),
    ]
    expected = {"GP_MAXFUNC": 1024, "GP_MAXARGS": 24, "GP_MAXVAR": 2048,
                "GP_MAXTYPE": 256, "GP_MAXGRAPH": 12, "N3IR31_MAX_FUNCTIONS": 1024}
    for name, value, row in checks:
        if value != expected[name]:
            errors.append(f"code: {name}={value}, docs/TARGETS.md declares {expected[name]}")
        if not re.search(row, targets):
            errors.append(f"docs/TARGETS.md:{line_of(targets, '| Limit |')}: "
                          f"limits row for {name} missing/changed (pattern {row!r})")
    # Native ceilings that live in strings/constants, not #defines.
    evidence = [
        ("src/nod3_ir43_tagged_emit.h", "max 24 arguments, 64 locals",
         "native params/locals ceiling (M13)"),
        ("src/nod3_ir43_tagged_emit.h", "literal slots 2048",
         "native literal slots (M13)"),
        ("src/nod3_native_pe64_gp29.c", "#define N35_TEXT_LITERALS 2048",
         "native literal slot table (M13)"),
        ("src/nod3_ir73_native_graph.h", "graph_count>GP_MAXGRAPH",
         "native graph module ceiling (M13)"),
        ("src/nod3_native_pe64_gp29.c", "#define N43_TEXT_CAPACITY 4194304u",
         "native 4 MiB text/file cap (M13)"),
        ("include/nod3_general_runtime.h", "n3g_call_depth>=256",
         "General recursion cap 256"),
        ("include/nod3_general_runtime.h", "#define N3G_MAX_ALLOC (64u * 1024u * 1024u)",
         "General 64 MiB heap budget"),
        ("include/nod3_general_runtime.h", "len>4*1024*1024",
         "General 4 MiB file read cap"),
    ]
    for rel, needle, label in evidence:
        if needle not in read(rel):
            errors.append(f"{rel}:1: evidence for {label} not found ({needle!r}); "
                          "docs/TARGETS.md may be stale")
    for row in (r"\| File read / text ops \| 4 MiB \| 4 MiB",
                r"\| Recursion \| explicit cap 256",
                r"\| Heap budget \| 64 MiB \| 64 MiB \|",
                r"\| Builtins \| 100 \| same 100 names"):
        if not re.search(row, targets):
            errors.append(f"docs/TARGETS.md: limits row missing/changed (pattern {row!r})")
    print(f"limits: {len(checks)} #define checks + {len(evidence)} code-evidence "
          "checks against docs/TARGETS.md table")


# ------------------------------------------------------- stale builtin count
def check_stale_counts() -> None:
    # Current-facing surfaces only. Dated reports keep historical counts.
    current = ["src/nod3c_unified_entry.c", "src/nod3c.c", "docs/TARGETS.md",
               "LLM_SPEC.md", "BUILDING.md", "docs/ROADMAP.md", "docs/COVERAGE.md",
               "docs/RELEASE_GATE.md", "docs/PACKAGES.md", "std/README.md",
               "bench/llm/README.md"]
    stale = re.compile(r"\b37\s*(?:/\s*37\s*)?(?:General\s+)?builtins?\b|37/37|37 names|37th")
    for rel in current:
        for n, line in enumerate(read(rel).splitlines(), 1):
            if stale.search(line):
                errors.append(f"{rel}:{n}: stale builtin count (real: 100): {line.strip()}")
    print(f"stale-count scan: {len(current)} current-facing files, "
          "historical reports exempt")


# ------------------------------------------------------------- cited files
SOURCE_PREFIXES = ("src/", "include/", "tests/", "examples/", "std/",
                   "tools/", "bench/", "grammar/", ".github/", "docs/")
GENERATED_PREFIXES = ("build_general/", "build/")
EXEMPT_CITATIONS = {
    "windows.h": "system header, not a repo file",
    "sqlite3.h": "system header, not a repo file (its absence is the M10 evidence)",
    "sqlite3.c": "SQLite amalgamation source, not vendored (M13 blocco 3 evidence)",
    "nod3-package.json": "package manifest name, not a repo file",
    "nod3.lock.json": "generated lockfile name, not a repo file",
    "SPEC.md": "generated package mini-spec name, not a repo file",
    "test.n3": "generated package test name, not a repo file",
    "index.json": "generated registry index name, not a repo file",
    "main.n3": "package entry-module example name, not a repo file",
    "MACRO_A_NATIVE_GC_ROOT_DECISION.json": "historical gate receipt, generated",
    "RUN_NATIVE_WINDOWS.bat": "historical dated README section, script not in repo",
    "examples/app/ledger.png": "generated app screenshot, excluded from source snapshots, regeneration in examples/app/README.md",
    "examples/app/ledger.gif": "generated app animation, excluded from source snapshots, regeneration in examples/app/GIF.md",
    "examples/app/ledger.db": "generated app database, regeneration in examples/app/README.md",
    "examples/app/ledger.wav": "generated app tone, regeneration in examples/app/README.md",
    "examples/app/studio_00.png": "generated app screenshot, excluded from source snapshots, regeneration in examples/app/STUDIO.md",
    "examples/app/studio_01.png": "generated app screenshot, excluded from source snapshots, regeneration in examples/app/STUDIO.md",
    "examples/app/studio_02.png": "generated app screenshot, excluded from source snapshots, regeneration in examples/app/STUDIO.md",
    "examples/app/island.png": "generated app screenshot, excluded from source snapshots, regeneration in examples/app/ISLAND.md",
    "examples/app/island.gif": "generated app animation, excluded from source snapshots, regeneration in examples/app/ISLAND.md",
}
ROOT_FILE = re.compile(r"^[A-Za-z0-9_][A-Za-z0-9_.-]*\.(md|n3|c|h|py|bat|sh|json|yml|txt|gbnf|toml)$")


def check_cited_files() -> None:
    docs = ["README.md", "docs/ROADMAP.md", "docs/TARGETS.md", "BUILDING.md",
            "docs/COVERAGE.md", "docs/RELEASE_GATE.md", "docs/PACKAGES.md",
            "std/README.md", "bench/llm/README.md"]
    checked = generated = 0
    for doc in docs:
        for n, line in enumerate(read(doc).splitlines(), 1):
            for cite in re.findall(r"`([^`\n]+)`", line):
                cite = cite.strip().rstrip(".,;:")
                if " " in cite or "*" in cite or "$" in cite:
                    continue
                if cite.startswith(GENERATED_PREFIXES) or cite.endswith(
                        (".exe", ".zip")):
                    generated += 1
                    warnings.append(f"{doc}:{n}: generated path cited (not in repo): {cite}")
                    continue
                if cite in EXEMPT_CITATIONS:
                    generated += 1
                    warnings.append(f"{doc}:{n}: exempt citation ({EXEMPT_CITATIONS[cite]}): {cite}")
                    continue
                if cite.startswith(SOURCE_PREFIXES) or ROOT_FILE.match(cite):
                    checked += 1
                    # citations may be repo-root-relative or relative to
                    # the citing document's own directory (std/README.md,
                    # bench/llm/README.md)
                    if not (ROOT / cite).exists() and \
                            not (ROOT / doc).parent.joinpath(cite).exists():
                        errors.append(f"{doc}:{n}: cited source file does not exist: {cite}")
    print(f"cited files: {checked} source citations checked, "
          f"{generated} generated-path citations (warnings)")


def check_coverage_and_bench() -> None:
    """M12: coverage matrix honesty anchors + bench task count."""
    coverage = read("docs/COVERAGE.md")
    for needle in ("| TLS / HTTPS / crypto | partial",
                   "| SQLite | partial",
                   "| WebAssembly | partial",
                   "| ML / data science | partial |",
                   "| GUI / desktop apps | partial |",  # M14 Blocco B: was not covered
                   # SUPERARE2 blocco 5: was not covered; Android
                   # exe+APK proven, device run/iOS still open.
                   "| Mobile (iOS/Android) | partial"):
        if needle not in coverage:
            errors.append(f"docs/COVERAGE.md: honesty anchor missing: {needle!r}")
    rows = [ln for ln in coverage.splitlines()
            if ln.startswith("| ") and any(
                f"| {st}" in ln or f"| **{st}**" in ln
                for st in ("covered", "partial", "not covered", "blocked"))]
    if len(rows) < 25:
        errors.append(f"docs/COVERAGE.md: only {len(rows)} matrix rows, expected >=25")
    import json as _json
    tasks = _json.loads(read("bench/llm/tasks_m12.json"))["tasks"]
    if len(tasks) != 15:
        errors.append(f"bench/llm/tasks_m12.json: {len(tasks)} tasks, expected 15")
    gate = read("docs/RELEASE_GATE.md")
    for needle in ("no decision taken", "IR80", "License",
                   "Clean-Windows", "SKIP with evidence"):
        if needle not in gate:
            errors.append(f"docs/RELEASE_GATE.md: section anchor missing: {needle!r}")
    print(f"coverage/bench: {len(rows)} matrix rows, {len(tasks)} M12 bench "
          f"tasks, release-gate anchors present")


# ------------------------------------------------- bare if/while syntax
def check_bare_if_while() -> None:
    """`if cond { }` / `while cond { }` (parens optional) is one
    shared sugar desugaring; every current-facing surface that
    declares control flow must declare both spellings, or the
    fresh-context failure of 2026-12-12 (11/12 on `expected '('`)
    returns. Historical reports are not checked."""
    evidence = [
        ("src/nod3_general_frontend.h", "gp_sugar_cond_body",
         "shared bare-condition desugaring"),
        ("src/nod3c_unified_entry.c", "gp_rewrite_namespaces(p);",
         "PE64 entry consumes the shared desugared tokens"),
        ("src/nod3c_gp36_entry.c", "gp_rewrite_namespaces(p);",
         "GP36 entry consumes the shared desugared tokens"),
        ("LLM_SPEC_CORE.md", "`if c {} else if c {} while c {}` (()opt.)",
         "core spec bare if/while example"),
        ("LLM_SPEC.md", "if b{}else if(b){}else{} while b{break;continue;} // () optional",
         "full spec bare+parenthesized example"),
        ("grammar/nod3_general.gbnf",
         'while-stmt ::= "while" ws ( "(" ws expr ws ")" | expr ) ws block',
         "grammar bare while"),
        ("docs/GENERAL_LANGUAGE.md", "parentheses around the condition are optional",
         "language doc bare if/while"),
    ]
    for rel, needle, label in evidence:
        if needle not in read(rel):
            errors.append(f"{rel}:1: {label} not found ({needle!r})")
    print(f"bare if/while: {len(evidence)} surface checks "
          "(frontend, PE64/GP36 entries, core+full spec, grammar, doc)")

# ------------------------------------------------- builtin shadowing
def check_shadow_builtin() -> None:
    """Builtin names are shadowable by locals/params/for only
    (local-first in the shared closure desugar; synthetic sugar
    calls keep the builtin meaning; top-level names stay reserved).
    Every current-facing surface must declare it, or the fresh f09
    failure (`var keys = []` -> reserved identifier) returns."""
    evidence = [
        ("src/nod3_closure_desugar.h", "Local-first resolution",
         "shared local-first call resolution"),
        ("src/nod3_general_frontend.h", "builtin name may be shadowed",
         "frontend declaration rule"),
        ("src/nod3_capabilities.h", "gp_mark_local_calls",
         "scope-aware capability marking"),
        ("LLM_SPEC_CORE.md",
         "builtin names shadowable by locals/params/for only",
         "core spec shadowing rule"),
        ("LLM_SPEC.md",
         "builtins shadowable by locals/params/for only",
         "full spec shadowing rule"),
        ("grammar/nod3_general.gbnf",
         "Builtin names may be shadowed by locals/params/for",
         "grammar shadowing note"),
        ("docs/GENERAL_LANGUAGE.md",
         "Builtin names may be shadowed by locals, parameters",
         "language doc shadowing rule"),
    ]
    for rel, needle, label in evidence:
        if needle not in read(rel):
            errors.append(f"{rel}:1: {label} not found ({needle!r})")
    print(f"shadow builtin: {len(evidence)} surface checks "
          "(closure, frontend, capabilities, core+full spec, "
          "grammar, doc)")

# ------------------------------------------------- runtime split TU decls
def check_runtime_split() -> None:
    """The declarations-only header is generated from the canonical
    runtime/pack headers by tools/nod3_runtime_split.py; the split
    build trusts it byte-for-byte (a stale one falls back to plain
    at build time, but drift must fail here, not silently). Also
    anchor the shape: every non-inline function/variable classified,
    nothing unclassified (the transformer raises), declarations
    materially smaller than the implementation TU."""
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "nod3_runtime_split", ROOT / "tools" / "nod3_runtime_split.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    try:
        decl, impl, stats = module.generate(ROOT / "include")
    except Exception as exc:
        errors.append(f"tools/nod3_runtime_split.py: generate failed: "
                      f"{exc}")
        return
    decls_path = ROOT / "include" / "nod3_general_runtime_decls.h"
    if not decls_path.exists():
        errors.append("include/nod3_general_runtime_decls.h: missing; "
                      "regenerate with tools/nod3_runtime_split.py "
                      "--write")
        return
    if decls_path.read_text(encoding="utf-8") != decl:
        errors.append("include/nod3_general_runtime_decls.h: stale "
                      "against canonical runtime/pack headers; "
                      "regenerate with tools/nod3_runtime_split.py "
                      "--write")
    if stats.get("func", 0) < 300 or stats.get("var", 0) < 50 \
            or stats.get("inline", 0) < 100:
        errors.append(f"runtime split stats implausible: {stats}")
    if len(decl) * 2 >= len(impl):
        errors.append(f"declarations header {len(decl)} bytes is not "
                      f"materially smaller than implementation "
                      f"{len(impl)} bytes")
    print(f"runtime split: decl {len(decl)} bytes vs impl "
          f"{len(impl)} bytes, {stats}")


def main() -> int:
    check_builtins()
    check_coverage_and_bench()
    check_limits()
    check_stale_counts()
    check_cited_files()
    check_bare_if_while()
    check_shadow_builtin()
    check_runtime_split()
    for w in warnings:
        print(f"WARN {w}")
    if errors:
        print(f"\n[FAIL] {len(errors)} inconsistency(ies):")
        for e in errors:
            print(f"  {e}")
        return 1
    print("\n[PASS] consistency: builtins, limits, stale counts, cited files, coverage/bench, bare if/while, shadow builtin, runtime split decls")
    return 0


if __name__ == "__main__":
    sys.exit(main())
