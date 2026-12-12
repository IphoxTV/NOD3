# NOD3 playground locale (WASM)

Apri `index.html` nel browser (funziona anche da `file://`: i `.wasm`
sono incorporati base64 in `demos.js`). Scegli un programma, cambia
gli argomenti, premi Esegui: il programma NOD3 precompilato gira come
WebAssembly/WASI con lo shim `playground.js` scritto in questo repo
(nessuna dipendenza esterna).

Demo: `fib` (argv n), `loop` (argv n), `wordcount` (esempio della
spec). Sorgenti mostrati nella pagina.

## Confini dichiarati

- Programmi **precompilati**: editare il sorgente e ricompilarlo nel
  browser non è incluso. Servirebbe nod3c compilato in wasm più un
  compilatore C&rarr;wasm nella pagina (o un interprete): prossimo
  passo, non finto qui.
- Shim WASI minimo: argv, stdin, stdout/stderr, clock, exit, sleep
  (busy-wait con tetto 5 s). Niente filesystem (path_* &rarr; NOENT,
  nessuna preopen), niente socket/processi: è il confine WASI già
  dichiarato in `LLM_SPEC.md`.
- Prova headless senza browser: `tests/superare_tooling_integration.py`
  esegue lo stesso shim sotto Node e confronta l'output col nativo.

## Rigenerare i demo

Serve una toolchain WASI fuori repo (wasi-sdk o Emscripten):

```sh
WASI_SDK_PATH=<sdk> python3 tools/playground/build_playground.py
```

Genera `<nome>.wasm` e `demos.js` in questa cartella.
