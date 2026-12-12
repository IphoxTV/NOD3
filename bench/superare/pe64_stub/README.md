# PE64 emitter on a Linux host (evidence tooling only)

Minimal `windows.h`/`io.h` stubs so the unified compiler
(`src/nod3c_unified_entry.c`, which includes the PE64 emitter) can be
compiled and run on Linux to prove emit-time behaviour (e.g. agent
programs are refused, benign programs emit an MZ PE). The stubs map
the few host calls the compiler itself makes (rename/remove/exe
path) to POSIX and return defined failures for the rest; they are
NOT a Windows SDK and must not be used to build a shipped compiler.

```sh
gcc -O1 -std=gnu11 -w -Ibench/superare/pe64_stub -Iinclude -Isrc \
  src/nod3c_unified_entry.c src/nod3_typed_ir.c -o /tmp/nod3c_unified -lm
/tmp/nod3c_unified --ir79-native-auto-gc-aslr-unwind prog.n3 prog.exe
```

Executing the emitted PE still needs Windows; nothing here claims
otherwise.
