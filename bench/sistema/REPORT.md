# Sistema tutto (2026-12-13) — sintesi con confini

Ordine del maintainer: sistemare tutto tranne mobile store; CI GitHub solo
dopo finito tutto (parent). Head partenza 37ce77c, CI42 verde.

- GUI/widget/3D/audio: widget veri come dati (checkbox/radio/slider/
  textinput/listbox/scrollbar/progress/menu/tabs), backend finestra
  Win32 nel pack (compilato contro stub, Windows vero in CI),
  macOS headless dichiarato, 3D software z-buffer (teiera 632 facce
  41 fps vs Python 22, hash comandi identico), audio decode/resample/
  ADSR/mixer. Test 61+18, regressioni graphics verdi.
- FFI: tipi handle/bytes/out handle/i32/f32, bytes output rifiutato
  compile-time, tools/nod3ffi.py header->dichiarazioni e --check
  contro header (firma sbagliata catturata prima di eseguire),
  playback ALSA reale su device null (11025 frame), device assente
  errore definito. Senza header resta fiducia dichiarata.
- Thread veri: pack try_thread_* (builtin 92->99), pthread/Win32,
  semantica copia profonda niente heap mutabile condiviso, channel,
  cancel cooperativo, GC in pausa con worker vivi dichiarato,
  capability thread esplicita, agent/PE64 rifiutano. Speedup
  2.02x min / 1.54x mediana su cella quota 1.5 CPU (tetto cella).
  Closure indiretta 2.11x min; fib parita' entro rumore.
- Ecosistema: registro offline firmato HMAC/Ed25519 opt-in,
  backtracking, yank/deprecate, mirror bundle, cache content-
  addressed, install atomico rollback, script mai eseguiti. 84/84.
- Installazione: layout relocabile unico CMake/Make/build.bat/bundle,
  tools/nod3_release.py bundle deterministico+verify+smoke logvault,
  CPack zip/tgz/txz, checksum, firma esclusa (decisione del maintainer).
  Windows/macOS non eseguiti qui: CI parent.
- Matmul: microkernel packed register-blocked FMA dichiarato,
  512: 30.6->3.54 ms t4 (75.9 GFLOPS), 1024: 506.8->23.5 ms,
  bit identici per thread/SIMD/percorso. numpy locale e' reference
  BLAS ~3 GFLOPS, non BLAS tuned: parita' BLAS tuned non dichiarata.

Escluso per ordine: mobile store/iOS, licenza, pubblicazione,
visibilita'. Resta fuori: Windows/macOS veri (CI), BLAS tuned
confronto, Cocoa nativo, clipping 3D near-plane/texture.
