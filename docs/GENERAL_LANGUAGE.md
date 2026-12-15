**Avviso GP34 (16 novembre 2026):** documento storico; non prova compatibilita o release GP34. Consultare README.md e docs/history/PROJECT_CURRENT_STATUS.md per il percorso nativo corrente.

# NOD3 General — GP01 (experimental, 14 November 2026)

**Status:** executable general-purpose **core** backed by C11, not a stable/general-purpose production release. The existing NOD3 graph compiler is preserved. This mode is additive and uses the same `nod3c` executable.

## Source example

```nod3
import "lib/text_utils.n3";

fn main() -> int {
    let words: map = tally("RED green red blue red");
    print("red:", get(words, "red"));
    return 0;
}
```

The example compiles with the NOD3 frontend and prints `red: 3`. `lib/text_utils.n3` is supplied.

## Compile and run

Linux/macOS with C11 compiler:

```bash
gcc -O2 -std=c11 -Wall -Wextra -Werror -Iinclude src/nod3c.c -lm -o nod3c
./nod3c --general examples/general/mod_main.n3 generated/myapp.c
gcc -O2 -std=c11 -Wall -Wextra -Werror -Iinclude generated/myapp.c -lm -o myapp
./myapp
```

Or `bash tools/legacy-windows/RUN_GENERAL_LINUX.sh examples/general/mod_main.n3` (builds and runs). `BUILD_GENERAL_WINDOWS_MSVC.bat` is provided but is **not yet verified** on Windows. It uses MSVC already installed on the machine; it does not install dependencies or modify the OS.

Regression (Linux + GCC + Python 3): `python3 tests/general_regression.py`.

## Grammar and semantics (GP01 subset)

- `import "subdir/file.n3";` at the top of a module. Import paths are local, relative, `.n3`, no `../` or absolute paths. Nested imports, deduplication, and function forward references work.
- `fn name(a: int, b: str) -> int { ... }`. Annotations optional (default `any`). Functions are top-level; global variables and nested functions are not implemented.
- `let x = expr;` is immutable; `var x: num = expr;` is mutable. Lexical block scopes, shadowing, and compile-time rejection of undefined variables and assignments to `let`. Builtin names may be shadowed by locals, parameters and for variables (local-first resolution; calling a shadowed non-function is the defined runtime `expected fn` error), but top-level `fn`/`type`/graph/import/native names stay reserved.
- `if bool_expr {...} else if bool_expr {...} else {...}`, `while bool_expr {...}` (parentheses around the condition are optional: `if (bool_expr) {...}` and `while (bool_expr) {...}` are the same core form), `break;`, `continue;`, `return expr;`, `{...}`. Conditions are strictly boolean and bodies are always blocks (no single-statement body).
- `num` = finite IEEE-754 64-bit value. `int` = finite whole number within exactly representable safe range (absolute value <= 2^53-1); it is **not** a distinct unbounded integer representation. `str` = immutable NUL-free UTF-8 byte string, `bool`, `list`, `map`, `nil`, and `any`.
- Type annotations are checked **at runtime**, not by a complete static type inference system. Invalid/unknown types in annotations are rejected while compiling.
- Typed-local inference: an unannotated `let`/`var` whose initializer is already a scalar (`int`/`num`/`bool` literal, comparison, arithmetic on typed locals, `len`, an `int`/`num`/`bool`-returning call, ...) gets native storage as if annotated, so scalar loops need no annotations for speed. A `var` keeps the inferred type only while every assignment in its scope is provably of that class; an `int` widened by a `num` assignment becomes `num` (`var y = 7; y = y / 2;` is `3.5`), and any other or unprovable assignment (`x = "s"`, `x = any_expr`, accumulation from `a[i]`) demotes it to the dynamic boxed form, so retyping programs keep working. The one divergence from boxed, shared with an explicit annotation: an inferred-`int` assignment leaving ±(2^53-1) raises the annotated `expected int` runtime error instead of rounding into a `num`. Explicit `: any` opts out. Parameters, boxed initializers (strings, lists, maps, records, indexing, field access) and closure-captured `var`s are not inferred.
- Arithmetic `+ - * / %`, comparisons `== != < <= > >=`, booleans `and/or/not` or `&&/||/!`; `+` concatenates two strings. `and/or` short-circuit. Function arguments and binary operands are evaluated left-to-right through generated temporary variables.
- Collections: `list(x, y)`, `map()`, `len(c)`, `push(list,item)`, `set(list_or_map,key,value)`, `get(map,key)`, `c[index]`, `has(map,key)`, `keys(map)`, `range(start,end)`. Lists/maps have reference-sharing semantics. Missing map keys return `nil`; list out-of-bounds raises a runtime error.
- Text: `print`, `str`, `type`, `split`, `join`, `lower` (ASCII only), `contains`, `slice` (byte offsets).
- I/O: `read_text`, `write_text`, `append_text`, `file_exists`, `read_stdin`, `args`, `env` — executed **by the native program**, with normal process filesystem/environment permissions. `write_text` overwrites. File reads currently limited to 4 MiB, stdin to 1 MiB.
- Math: `sqrt`, `abs`, `floor`, `ceil`, numeric `/` rejects zero divisor and non-finite results. `%` requires integral numeric operands.
- Assertions: `assert(condition)` and `assert(condition, "message")`; `main()` returns a numeric exit code 0–255 or `nil` for success.
- Runtime errors terminate with exit status 2 and a function-stack trace. Compiler errors report file, line, column and reject generation.

## Implementation limits that matter

1. **This is not a replacement for the graph-oriented NOD3 DSL.** The original `in!`, `v!`, `prove`, `seek`, JIT, WASM and WGSL paths remain available in the old mode, with unchanged syntax and existing limitations. GP01 and graph mode do not yet call one another.
2. Runtime uses **program-lifetime allocation** with a 64 MiB tracked-allocation budget (plus allocator metadata). It reclaims objects at program exit; it is **not a tracing garbage collector** or a production solution for long-running programs. Recursive calls are limited to depth 256.
3. The backend for GP01 is **portable C11 only**. GP01 has not been certified on Windows with MSVC, nor on native GP01 WASM/WebGPU. Do not infer GP01 portability from the previous graph-backend Windows verification.
4. No exception handling, nominal `type` declarations, closures, generics, async, networking, OS process API or package manager. API and syntax may evolve.
5. String operations use byte lengths and byte offsets. No Unicode grapheme/casefold implementation.
6. Limits: source <=512 KiB/module, total imported content <=2 MiB, <=32 files, depth <=12, <=16,000 tokens, <=128 functions, <=24 function arguments, <=64 expression temporaries, <=2 MiB generated C per program.
7. Compilation is not a sandbox. User-authored code that uses `read_text`, `write_text`, etc. runs with the permissions of the process that executes it.
8. The `GP01` corpus is a finite collection of regression checks, not proof of safety or correctness for all programs.

## Technical decision

The GP frontend extends `src/nod3c.c` through `src/nod3_general_frontend.h`, emitting code that uses `include/nod3_general_runtime.h`. The numerical code path is not rewritten. We follow the general design principle of separating lexing/parsing, validation, runtime and backends — established practice in existing languages such as Lua — while retaining NOD3's distinct numerical graph work. This is an implementation choice, not a claim of innovation over Lua or C.

## Next quality gates before declaring NOD3 general-purpose stable

- **GP02 — Language semantics:** user-defined record types and a coherent `type` system, runtime error recovery and better source stack traces; imports with clear namespace rules.
- **GP03 — Memory:** deterministic ownership/refcounting or tracing collection under cyclic graphs; bounded long-running stress tests.
- **GP04 — Unification:** expose graph `in!/v!/prove/seek` as callable modules/services from GP mode without duplicating numerical semantics.
- **GP05 — Portability/release:** full MSVC/Clang/GCC corpus, bounded property/fuzz tests, packaging and documented standard library; reproducible CLI program across Linux/Windows; no silent unsupported constructs.

Only after those gates, an evidence-based release decision as a general-purpose language can be considered. The current result demonstrates a **working general programming core**, not a production-grade language.
