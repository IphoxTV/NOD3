# Desktop complesso: `std/desktop.n3` sopra `std/ui.n3`

Interfaccia desktop complessa come **dati**: una schermata è una
lista di nodi-mappa (`dk_*`: menubar, toolbar, tree, table, split,
dialog, statusbar, textarea, groupbox; widget `ui_*`; contenitori
di layout `dk_vbox`/`dk_hbox`/`dk_grid` annidabili), il rendering è
una funzione pura che abbassa i nodi ai comandi del graphics pack,
l'input è una transizione pura stato+evento → stato+azione. Il
modulo non apre finestre e non legge niente dal sistema operativo:
la stessa schermata gira headless nei test o nella finestra nativa
del pack (`docs/graphics.md`). Mini-spec: questo file più l'header
di `std/desktop.n3`, che documenta metriche e API in testa al file.
Verifica: `tests/desktop_unit.py` (96 PASS) e
`tests/desktop_scenarios.py` (131 PASS), programmi NOD3 contro il
modulo reale.

Testo e superfici usano i comandi nuovi del backend:
`["ptext",x,y,size,r,g,b,text]` (font proporzionale anti-alias,
size 9..28, y = top) e `["rrect",x,y,w,h,radius,r,g,b]` per
pannelli, bottoni, menu e righe selezionate. Il vecchio comando
`text` 3x5 non viene più emesso da ui/desktop. Corpo 13, piccolo
11, titolo dialog 17.

## Metriche

| elemento | misura |
|---|---|
| menubar | h 30, item larghi quanto l'etichetta + 28, dropdown riga 24, min w 180 |
| toolbar | h 36, item a larghezza uguale, inset 4 |
| statusbar | h 26, testo size 11, pad-x 12 |
| tree | riga 22, indent 18/livello, label a x+26+18·depth |
| table | header 26, riga 22, celle pad-x 10, zebra sulle righe dispari |
| textarea | linea max(18, font+7), pad 12/10, font 9..28 (default 13), caret/selezione/riga corrente se focus |
| dialog | title bar 36 (titolo 17, sottolineatura accent, ombra), corpo da y+48 linea 20 con word-wrap, bottoni 96×32 gap 8 margine 12 |
| groupbox | cornice da y+8, titolo size 11 |
| widget ui (h consigliata) | checkbox/radio 24, slider 36 con label, textinput 30, listbox riga 22, menu/tabs 30, progress 22, button 34, dropdown menu riga 24 |

Il testo non sfora mai la sua scatola: `dk_text_width(text,size)`
(= `ui_text_width`) stima l'advance con classi carattere
conservative rispetto agli advance reali del font (spazio/narrow 5,
`@` 15, `W` 14, `%` 13, `m`/`M` 12, `w`/maiuscole 11, cifre 9,
resto 8.5 a size 14, scala lineare; non-ASCII contato per byte
UTF-8, sovrastima ulteriore) e `dk_truncate(text,size,max_w)`
taglia con `...` restando dentro `max_w`.

## Layout contenitori

```nod3
import "std/desktop.n3";
fn main() -> int {
    var root: map = dk_vbox("root", list(
        dk_menubar("menu", 0, 0, 10, list("File", "Edit")),
        dk_flex(dk_hbox("body", list(
            dk_minmax(dk_flex(dk_tree("files", 0, 0, 200, 10,
                                      list("src", "docs")), 1),
                      160, 0, 260, 0),
            dk_flex(dk_textarea("editor", 0, 0, 400, 10, "code"),
                    3)), dk_box_opts(8, 8)), 1),
        dk_statusbar("status", 0, 0, 10, "Ready")), dk_opts());
    var flat: list = dk_layout(list(root), 0, 0, 1100, 720);
    var state: map = dk_state_new();
    let frame: map = dk_render(list(root), dk_theme("dark"),
                               state["focus"]);
    print(frame["ok"], len(flat));
    return 0;
}
```

- `dk_vbox(id,children,opts)`, `dk_hbox(id,children,opts)`,
  `dk_grid(id,children,cols,opts)`: nodi-dato con figli; `opts` è
  una mappa (`dk_opts()` default, `dk_box_opts(gap,padding)`):
  `gap`, `padding` (numero, `[x,y]` o `[l,t,r,b]`), `align`
  `stretch|start|center|end` (asse trasversale), `justify`
  `start|center|end` (avanzo asse principale); grid anche
  `row_gap`/`col_gap`, `rows` (0 = auto), `col_weights`/
  `row_weights`.
- Campi figlio: `flex` (peso ≥ 0, default 0 = misura naturale;
  la base di un figlio flex è il suo minimo), `min_w/min_h/
  max_w/max_h` (0 = non impostato), grid `col`/`row` (-1 = auto)
  e `col_span`/`row_span`. Helper `dk_flex`, `dk_span`, `dk_place`,
  `dk_minmax`. I minimi sono rispettati anche se sforano il
  contenitore; i massimi cappano la crescita flex e il surplus si
  ridistribuisce. I figli ui vanno creati con w/h plausibili (i
  costruttori widget validano i minimi storici): il layout li
  sovrascrive.
- `dk_layout(nodes,x,y,w,h)` → lista piatta di foglie con
  geometria assoluta (le stesse mappe, mutate in place; anche i
  contenitori ricevono x/y/w/h). Un nodo singolo riempie l'area,
  più nodi si impilano come vbox implicito. `dk_layout_checked`
  restituisce `{ok,value,error}`. Layout invalido: lista vuota /
  `ok:false`, geometria ripristinata, errore definito
  `invalid_layout:<id>:children|opts|gap|padding|align|justify|
  cols|rows|weights|flex|min|max|span|place|overlap|geometry`.
- `dk_render`/`dk_event`/`dk_a11y_tree`/`dk_a11y_validate`
  accettano i contenitori direttamente: ogni contenitore si
  appiattisce con il proprio x/y/w/h (impostali, o chiama prima
  `dk_layout`). Focus (Tab depth-first), drag&drop, wheel e
  clipboard applicativa funzionano identici via contenitori.
  L'ordine di disegno è depth-first; il dropdown menubar aperto si
  disegna per ultimo, sopra i nodi successivi.
- Menu, tree, table, textarea: `dk_menubar_menus(node, menus)`
  dà a ogni titolo la sua lista di comandi (`"Etichetta\tCtrl+N"`,
  `"-"` separatore non selezionabile; senza `menus` il dropdown
  elenca i titoli, comportamento legacy). `selected` è il titolo,
  `menu_cursor` il comando evidenziato; click sul titolo aperto
  chiude, hover cambia titolo, frecce/Home/End muovono il cursore
  saltando i separatori, azione `menu:<etichetta>`. Gli item tree
  hanno `branch` (default true): collassare nasconde i discendenti,
  le foglie hanno marker `·`, Left/Right vanno a genitore/figlio,
  type-ahead per iniziale, `dk_tree_visible` elenca le righe
  visibili. La table accetta `dk_table_weights`, il click
  sull'header ordina (stabile, numerico con virgola decimale e
  suffissi B/KB/MB/GB, azione `sorted:ID:COL:asc|desc`, freccia
  nell'header), PageUp/PageDown si muovono di una pagina visibile.
  La textarea ha selezione (`sel_anchor`, shift+frecce, Ctrl+A,
  drag-select, click posiziona il cursore), Home/End di riga,
  Ctrl+Home/End di documento, Up/Down per riga, `font_size`
  9..28; copy/cut usano la selezione (intero campo senza
  selezione), paste inserisce al cursore o sostituisce la
  selezione. Tree/table/textarea con overflow disegnano una
  scrollbar (thumb, non trascinabile); il focus ring è grande
  quanto l'item/riga selezionato, non quanto il nodo; la wheel
  accumula delta frazionari (`wheel_acc`) fino alla riga intera;
  il drag dei widget ui (slider) persiste tra eventi
  (`ui_dragging` nello stato). L'hover è vivo: il motion aggiorna
  `state.ui_hover` per i widget ui e `hover_index` per i
  sotto-item dk (titoli/item barra, righe tree/table, bottoni
  dialogo, split), con anello `muted` da tema (focus = `accent`,
  mai giallo/bianco hardcoded, invisibili sul tema chiaro); un
  menu aperto possiede il puntatore e azzera l'hover widget, e
  `changed` scatta solo quando l'hover si muove davvero. Anche
  il textinput ha selezione (`sel_anchor`, Ctrl+A, shift+frecce,
  Ctrl+frecce per parola, drag/shift-click; digitare e incollare
  sostituiscono la selezione, Ctrl+lettera non digita mai).
  I nodi `disabled` rendono in `muted`/`panel2`: niente fill di
  selezione, niente anello focus/hover, e sul tema chiaro non
  diventano più scuri dell'abilitato. La textarea con
  `read_only=true` resta navigabile/selezionabile/copiabile ma
  rifiuta modifiche (cut/paste rispondono azione `readonly`).
  Il dropdown menubar è clampato dentro la barra (label
  troncata fuori dalla shortcut) e l'hover sul separatore
  azzera il cursore comando.
- Restano semplificazioni dichiarate: `dk_groupbox` è cornice +
  titolo, non contenitore; `dk_split` è un divisore con ratio, non
  dispone i pannelli; i menu sono a un livello (niente sottomenu,
  checkmark o voci disabilitate); il tree è piatto con
  depth/branch/expanded; la table non ha resize colonna o editing;
  il dialog non è modale di suo (la modalità la impone l'app).

## Temi e contrasto

`dk_theme(name)` → `{name,bg,panel,panel2,text,muted,accent,
border,sel,on_sel,on_accent}` per `light`/`dark`/`high_contrast`;
nome sconosciuto = palette light con `error:"unknown_theme:<nome>"`,
e `dk_render` la rifiuta. I widget ui delegati da `dk_render`
ricevono la palette del tema (`ui_render_state_pal`), quindi
seguono il tema chiaro/scuro invece di restare scuri. Tutte le
coppie testo/sfondo dei temi incorporati passano il contrasto WCAG
≥ 4.5 (accent/focus ≥ 3), verificato numericamente nei test con
`dk_contrast_ratio(a,b)` e `dk_theme_contrast_errors(theme)`, che
segnala `low_contrast:<fg>_on_<bg>:<ratio>` per palette custom
sotto soglia. I temi non seguono le impostazioni del sistema.

## Accessibilità

- `dk_a11y_tree(nodes)`: voci depth-first `{id, role, label,
  description, shortcut, focusable, focus_order, live, state:
  {selected, open, scroll, disabled, checked, expanded, value,
  value_text}}`. Contenitori = ruolo `group`, rect =
  `presentation`. `focus_order` è l'ordine di traversata 1-based
  delle foglie focusabili (un `focus_order` esplicito sul nodo
  vince), 0 altrimenti. `live` viene dal campo nodo
  (`polite`/`assertive`/`""`, statusbar default `polite`).
  `description`/`shortcut` si impostano sui nodi; in assenza la
  descrizione è generata dal tipo (es. "Tree, 5 items") e
  `value_text` descrive slider/progress/split/selezioni
  ("30 of 100", "72%", "item 2 of 5: src").
- `dk_a11y_validate(nodes)`: errori `missing_id`, `duplicate_id`,
  `missing_label`, `focusable_without_label`,
  `duplicate_shortcut`, `duplicate_focus_order`, `invalid_live`,
  `invalid_node`, `invalid_layout:...`. Nodi decorativi senza id e
  non focusabili sono esenti.
- `dk_a11y_warnings(nodes)`: rilievi morbidi
  `focusable_without_shortcut:<id>` e `missing_description:<id>`.
- `dk_a11y_audit(nodes,theme)` → `{errors, warnings}` con gli
  errori di contrasto del tema aggiunti agli errors.
- `dk_a11y_announce(state,text,priority)` imposta la live region
  nello stato (`live_text`/`live_priority`/`live_seq`, seq
  incrementa a ogni annuncio; priorità invalida = `false`, niente
  cambia). `dk_a11y_live(state)` la rilegge.

Confine onesto: è una struttura dati dell'app — per test, audit e
un futuro backend nativo — **non** è esposta a screen reader di
sistema (niente UI Automation/MSAA, NSAccessibility, AT-SPI).

## Eventi, drag&drop, clipboard, DPI

`dk_event(state,nodes,event)` → `{ok,action,changed,error}`, stato
e nodi mutati in place; evento invalido/nodo invalido/layout
invalido rifiutato intero senza mutazioni. Azioni: `menu:ITEM`,
`toolbar:ITEM`, `dialog:BUTTON`, `drop:SRC->DST`,
`sorted:ID:COL:asc|desc`, `copy`, `cut`,
`paste`, più `changed:ID`/`pressed:ID`/`submitted:ID` dai widget
ui. Drag&drop e clipboard sono **stato dell'app**, non del sistema
operativo: niente drag verso altre app, `state.clipboard` non è la
clipboard OS, niente IME/composizione (il testo arriva come key
event finiti). `dk_dpi_scale(nodes,factor)` copia in profondità e
scala x/y/w/h più gap/padding dei contenitori ricorsivamente;
fattore ≤ 0 = lista vuota. Non c'è query DPI al sistema e le
costanti interne (riga 22, font 13) non scalano: è un
ridimensionamento geometrico, non rendering DPI-aware.
