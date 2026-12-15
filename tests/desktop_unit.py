#!/usr/bin/env python3
"""std/desktop.n3 unit scenarios: themes, constructors, render
(incl. ui delegation + whole-render refusal), dk_event (tab order,
arrows, menu, dialog, split drag, wheel, drag&drop, clipboard,
Esc), a11y tree/validate, DPI scaling. The scenarios run as a NOD3
program importing std/desktop.n3; this wrapper compiles+runs it via
tools/nod3.py and reports the PASS count."""
from __future__ import annotations

import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]

UNIT = r'''
import "std/desktop.n3";

fn expect(name: str, cond: bool) -> int {
    if (cond) { print("PASS", name); return 0; }
    print("FAIL", name);
    return 1;
}
fn ev_key(state: map, nodes: list, key: str) -> map {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", key); set(e, "down", true);
    return dk_event(state, nodes, e);
}
fn ev_ctrl(state: map, nodes: list, key: str) -> map {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", key); set(e, "down", true);
    set(e, "ctrl", true);
    return dk_event(state, nodes, e);
}
fn ev_mouse(state: map, nodes: list, x: int, y: int, button: int,
            down: bool) -> map {
    var e: map = map();
    set(e, "kind", "mouse"); set(e, "x", x); set(e, "y", y);
    set(e, "button", button); set(e, "down", down);
    return dk_event(state, nodes, e);
}
fn ev_wheel(state: map, nodes: list, x: int, y: int,
            delta: int) -> map {
    var e: map = map();
    set(e, "kind", "wheel"); set(e, "x", x); set(e, "y", y);
    set(e, "delta", delta);
    return dk_event(state, nodes, e);
}
fn tree_item(label: str, depth: int, expanded: bool) -> map {
    var m: map = map();
    set(m, "label", label); set(m, "depth", depth);
    set(m, "expanded", expanded);
    return m;
}
fn has_cmd_text(cmds: list, text: str) -> bool {
    var i: int = 0;
    while (i < len(cmds)) {
        if (cmds[i][0] == "ptext" and cmds[i][7] == text) {
            return true;
        }
        i = i + 1;
    }
    return false;
}
fn has_cmd_kind(cmds: list, kind: str) -> bool {
    var i: int = 0;
    while (i < len(cmds)) {
        if (cmds[i][0] == kind) { return true; }
        i = i + 1;
    }
    return false;
}

fn ev_shift(state: map, nodes: list, key: str) -> map {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", key); set(e, "down", true);
    set(e, "shift", true);
    return dk_event(state, nodes, e);
}
fn count_rrect_color(cmds: list, color: list) -> int {
    var n: int = 0;
    var i: int = 0;
    while (i < len(cmds)) {
        if (cmds[i][0] == "rrect" and cmds[i][6] == color[0] and
            cmds[i][7] == color[1] and cmds[i][8] == color[2]) {
            n = n + 1;
        }
        i = i + 1;
    }
    return n;
}
fn ptext_color(cmds: list, text: str) -> list {
    var i: int = 0;
    while (i < len(cmds)) {
        if (cmds[i][0] == "ptext" and cmds[i][7] == text) {
            return list(cmds[i][4], cmds[i][5], cmds[i][6]);
        }
        i = i + 1;
    }
    return list(-1, -1, -1);
}
fn main() -> int {
    var failures: int = 0;
    # ---- themes ----
    let light: map = dk_theme("light");
    let dark: map = dk_theme("dark");
    let hc: map = dk_theme("high_contrast");
    failures += expect("theme light fields",
        light["name"] == "light" and len(light["bg"]) == 3 and
        len(light["panel"]) == 3 and len(light["panel2"]) == 3 and
        len(light["text"]) == 3 and len(light["muted"]) == 3 and
        len(light["accent"]) == 3 and len(light["border"]) == 3 and
        len(light["sel"]) == 3);
    failures += expect("theme dark differs",
        dark["name"] == "dark" and dark["bg"][0] < light["bg"][0]);
    failures += expect("theme high_contrast",
        hc["name"] == "high_contrast" and hc["bg"][0] == 0 and
        hc["text"][0] == 255);
    let unknown: map = dk_theme("sepia");
    failures += expect("theme unknown defined error",
        unknown["error"] == "unknown_theme:sepia" and
        unknown["name"] == "sepia");

    # ---- constructors ----
    let menubar: map = dk_menubar("menu", 0, 0, 300,
                                  list("File", "Edit", "Help"));
    let toolbar: map = dk_toolbar("tools", 0, 24, 300,
                                  list("New", "Open", "Save"));
    var tree_items: list = list();
    var ti: int = 0;
    while (ti < 12) {
        push(tree_items, tree_item("node" + str(ti), ti % 3, true));
        ti += 1;
    }
    let tree: map = dk_tree("tree", 0, 52, 200, 90, tree_items);
    var rows: list = list();
    var ri: int = 0;
    while (ri < 15) {
        push(rows, list("r" + str(ri), str(ri * 2)));
        ri += 1;
    }
    let table: map = dk_table("table", 210, 52, 240, 110,
                              list("Name", "Value"), rows);
    let split: map = dk_split("split", 0, 160, 200, 100, 0.4, true);
    let dialog: map = dk_dialog("dlg", 100, 80, 320, 180, "Confirm",
                                "Really delete?",
                                list("Cancel", "Delete"));
    let status: map = dk_statusbar("status", 0, 280, 450, "Ready");
    let area: map = dk_textarea("area", 210, 170, 240, 90,
                                "line1\nline2\nline3\nline4\nline5\nline6");
    let group: map = dk_groupbox("grp", 0, 270, 200, 60, "Options");
    failures += expect("ctor kinds and geometry",
        menubar["kind"] == "dk_menubar" and menubar["h"] == 30 and
        toolbar["kind"] == "dk_toolbar" and toolbar["h"] == 36 and
        tree["kind"] == "dk_tree" and table["kind"] == "dk_table" and
        split["kind"] == "dk_split" and dialog["kind"] == "dk_dialog" and
        status["kind"] == "dk_statusbar" and status["h"] == 26 and
        area["kind"] == "dk_textarea" and
        group["kind"] == "dk_groupbox");
    failures += expect("ctor state fields",
        menubar["selected"] == 0 and menubar["open"] == false and
        menubar["scroll"] == 0 and menubar["focusable"] == true and
        status["focusable"] == false and group["focusable"] == false and
        dialog["open"] == true and dialog["selected"] == 0 and
        area["cursor"] == len(area["text"]));
    failures += expect("ctor labels",
        len(menubar["label"]) > 0 and dialog["label"] == "Confirm" and
        status["label"] == "Ready" and group["label"] == "Options" and
        len(table["label"]) > 0 and len(tree["label"]) > 0);
    failures += expect("ctor copies and clamps",
        dk_split("s2", 0, 0, 100, 100, 2, false)["ratio"] == 0.95 and
        dk_split("s3", 0, 0, 100, 100, -1, true)["ratio"] == 0.05);
    let padded: map = dk_table("pad", 0, 0, 100, 60, list("A", "B"),
                               list(list("only"), list("x", "y", "z")));
    failures += expect("table rows padded/truncated",
        padded["rows"][0][1] == "" and len(padded["rows"][1]) == 2);

    # ui widgets mixed in (constructors from ui.n3 via desktop)
    let check: map = ui_checkbox("chk", 10, 340, 140, 20, "Enabled",
                                 false)["value"];
    let input: map = ui_textinput("name", 160, 340, 180, 24, "abc",
                                  "name", 20)["value"];
    let listbox: map = ui_listbox("lb", 350, 330, 120, 60,
                                  list("One", "Two", "Three"), 0,
                                  3)["value"];
    var nodes: list = list(menubar, toolbar, tree, table, split,
                           area, status, group, check, input, listbox);

    # ---- render ----
    let rendered: map = dk_render(nodes, dark, "tree");
    failures += expect("render ok clear first",
        rendered["ok"] and rendered["error"] == nil and
        rendered["value"][0][0] == "clear" and
        rendered["value"][0][1] == dark["bg"][0]);
    failures += expect("render has dk and ui text",
        has_cmd_text(rendered["value"], "File") and
        has_cmd_text(rendered["value"], "Name") and
        has_cmd_text(rendered["value"], "Ready") and
        has_cmd_text(rendered["value"], "Enabled") and
        has_cmd_text(rendered["value"], "abc"));
    failures += expect("render focus ring box",
        has_cmd_text(rendered["value"], "node0"));
    var with_dialog: list = list(dialog);
    let dlg_render: map = dk_render(with_dialog, light, "dlg");
    failures += expect("render dialog",
        dlg_render["ok"] and
        has_cmd_text(dlg_render["value"], "Confirm") and
        has_cmd_text(dlg_render["value"], "Delete"));
    failures += expect("render unknown theme refused",
        not dk_render(nodes, unknown, "")["ok"] and
        dk_render(nodes, unknown, "")["error"] ==
            "unknown_theme:sepia" and
        dk_render(nodes, unknown, "")["value"] == nil);
    var broken: map = dk_tree("bad", 0, 0, 100, 60,
                              list(tree_item("x", 0, false)));
    set(broken, "selected", 9);
    let bad_render: map = dk_render(list(menubar, broken), light, "");
    failures += expect("render invalid node refused whole",
        not bad_render["ok"] and bad_render["value"] == nil and
        bad_render["error"] == "invalid_desktop_node:bad:items");
    var alien: map = map();
    set(alien, "kind", "hologram"); set(alien, "id", "h");
    failures += expect("render unknown kind refused",
        dk_render(list(alien), light, "")["error"] ==
            "invalid_ui_node:hologram");

    # ---- state ----
    var state: map = dk_state_new();
    failures += expect("state_new fields",
        state["focus"] == "" and state["clipboard"] == "" and
        state["drag_id"] == "" and state["drag_payload"] == "" and
        state["menu_open"] == "" and state["dialog"] == "" and
        state["dpi"] == 1 and state["theme_name"] == "light" and
        state["scroll"] == 0);

    # ---- tab / shift-tab focus order ----
    var r: map = ev_key(state, nodes, "Tab");
    failures += expect("tab to first focusable",
        r["ok"] and r["changed"] and state["focus"] == "menu");
    ev_key(state, nodes, "Tab");
    failures += expect("tab to toolbar", state["focus"] == "tools");
    ev_key(state, nodes, "ShiftTab");
    failures += expect("shift-tab back", state["focus"] == "menu");
    var shift_ev: map = map();
    set(shift_ev, "kind", "key"); set(shift_ev, "key", "Tab");
    set(shift_ev, "down", true); set(shift_ev, "shift", true);
    dk_event(state, nodes, shift_ev);
    failures += expect("shift field wraps to last",
        state["focus"] == "lb");

    # ---- arrows: listbox (ui), tree, table ----
    ev_key(state, nodes, "Down");
    failures += expect("listbox arrow via ui",
        listbox["selected"] == 1);
    set(state, "focus", "tree");
    ev_key(state, nodes, "Down");
    ev_key(state, nodes, "Down");
    failures += expect("tree arrows", tree["selected"] == 2);
    ev_key(state, nodes, "Right");
    failures += expect("tree right expanded goes child",
        tree["selected"] == 3);
    ev_key(state, nodes, "Left");
    failures += expect("tree collapse",
        tree["items"][3]["expanded"] == false);
    ev_key(state, nodes, "End");
    failures += expect("tree End scrolls",
        tree["selected"] == 11 and tree["scroll"] > 0);
    set(state, "focus", "table");
    ev_key(state, nodes, "Down");
    failures += expect("table arrow", table["selected"] == 1);
    ev_key(state, nodes, "PageDown");
    failures += expect("table PageDown by visible page",
        table["selected"] == 4);
    ev_key(state, nodes, "Up");
    failures += expect("table Up", table["selected"] == 3);

    # ---- menu open / choose (mouse dropdown, keyboard, Esc) ----
    r = ev_mouse(state, nodes, 80, 12, 1, true);
    failures += expect("menubar click opens",
        r["ok"] and r["action"] == "" and menubar["open"] and
        menubar["selected"] == 1 and state["menu_open"] == "menu" and
        state["focus"] == "menu");
    # dropdown: x = 1*100, rows 24px from y=30+4; pick row 2 = Help
    r = ev_mouse(state, nodes, 170, 87, 1, true);
    failures += expect("menu dropdown choose",
        r["action"] == "menu:Help" and not menubar["open"] and
        state["menu_open"] == "");
    set(state, "focus", "menu");
    ev_key(state, nodes, "Return");
    failures += expect("menu keyboard open", menubar["open"]);
    ev_key(state, nodes, "Down");
    failures += expect("menu keyboard cursor moves command",
        menubar["menu_cursor"] == 1 and menubar["selected"] == 1);
    r = ev_key(state, nodes, "Return");
    failures += expect("menu keyboard choose command",
        r["action"] == "menu:Edit" and not menubar["open"]);
    ev_mouse(state, nodes, 50, 12, 1, true);
    r = ev_key(state, nodes, "Escape");
    failures += expect("Esc closes menu",
        r["changed"] and not menubar["open"] and
        state["menu_open"] == "");

    # ---- toolbar ----
    r = ev_mouse(state, nodes, 250, 38, 1, true);
    failures += expect("toolbar click action",
        r["action"] == "toolbar:Save" and toolbar["selected"] == 2);

    # ---- dialog buttons (mouse, keyboard, Esc) ----
    var dlg_nodes: list = list(dialog);
    var dlg_state: map = dk_state_new();
    # buttons 96x32 right-aligned: Delete x=312..408, y=216..248
    r = ev_mouse(dlg_state, dlg_nodes, 360, 235, 1, true);
    failures += expect("dialog button mouse",
        r["action"] == "dialog:Delete" and not dialog["open"] and
        dlg_state["dialog"] == "");
    set(dialog, "open", true);
    set(dialog, "selected", 0);
    set(dlg_state, "focus", "dlg");
    ev_key(dlg_state, dlg_nodes, "Right");
    r = ev_key(dlg_state, dlg_nodes, "Return");
    failures += expect("dialog keyboard choose",
        r["action"] == "dialog:Delete" and not dialog["open"]);
    set(dialog, "open", true);
    r = ev_key(dlg_state, dlg_nodes, "Escape");
    failures += expect("Esc closes dialog",
        r["action"] == "" and r["changed"] and not dialog["open"]);

    # ---- split drag + keys ----
    set(state, "focus", "split");
    let ratio0: num = split["ratio"];
    ev_key(state, nodes, "Right");
    failures += expect("split arrow ratio",
        split["ratio"] > ratio0);
    r = ev_mouse(state, nodes, 150, 210, 1, true);
    failures += expect("split drag start sets ratio",
        state["drag_id"] == "split" and split["ratio"] == 0.75);
    ev_mouse(state, nodes, 100, 210, 0, false);
    failures += expect("split drag move", split["ratio"] == 0.5);
    ev_mouse(state, nodes, 100, 210, 1, false);
    failures += expect("split drag end", state["drag_id"] == "");

    # ---- wheel scroll ----
    set(tree, "scroll", 0);
    r = ev_wheel(state, nodes, 50, 80, 3);
    failures += expect("wheel tree down",
        r["changed"] and tree["scroll"] == 3 and
        state["scroll"] == 3);
    ev_wheel(state, nodes, 50, 80, -10);
    failures += expect("wheel tree clamp top", tree["scroll"] == 0);
    set(table, "scroll", 0);
    ev_wheel(state, nodes, 300, 100, 100);
    failures += expect("wheel table clamp bottom",
        table["scroll"] == 12);
    r = ev_wheel(state, nodes, 300, 200, 2);
    failures += expect("wheel textarea",
        r["changed"] and area["scroll"] == 2);
    r = ev_wheel(state, nodes, 440, 300, 2);
    failures += expect("wheel empty no change",
        not r["changed"] and r["action"] == "");

    # ---- drag & drop tree -> table ----
    set(tree, "scroll", 0);
    ev_mouse(state, nodes, 60, 52 + 22 + 5, 1, true);
    failures += expect("drag arm on tree row",
        state["drag_id"] == "tree" and
        state["drag_payload"] == "node1" and tree["selected"] == 1);
    r = ev_mouse(state, nodes, 300, 100, 1, false);
    failures += expect("drop action and payload kept",
        r["action"] == "drop:tree->table" and
        state["drag_id"] == "" and
        state["drag_payload"] == "node1");
    set(table, "scroll", 0);
    ev_mouse(state, nodes, 260, 52 + 26 + 5, 1, true);
    failures += expect("drag arm on table row",
        state["drag_id"] == "table" and
        state["drag_payload"] == "r0,0");
    r = ev_mouse(state, nodes, 260, 90, 1, false);
    failures += expect("drop on self cancels",
        r["action"] == "" and state["drag_id"] == "" and
        state["drag_payload"] == "");

    # ---- clipboard on textarea and textinput ----
    set(state, "focus", "area");
    r = ev_ctrl(state, nodes, "c");
    failures += expect("clipboard copy textarea",
        r["action"] == "copy" and
        state["clipboard"] == area["text"]);
    r = ev_ctrl(state, nodes, "x");
    failures += expect("clipboard cut textarea",
        r["action"] == "cut" and area["text"] == "" and
        len(state["clipboard"]) > 0);
    r = ev_ctrl(state, nodes, "v");
    failures += expect("clipboard paste textarea",
        r["action"] == "paste" and
        area["text"] == state["clipboard"]);
    set(state, "focus", "name");
    r = ev_ctrl(state, nodes, "c");
    failures += expect("clipboard copy textinput",
        r["action"] == "copy" and state["clipboard"] == "abc");
    ev_ctrl(state, nodes, "x");
    failures += expect("clipboard cut textinput",
        input["text"] == "" and state["clipboard"] == "abc");
    r = ev_ctrl(state, nodes, "v");
    failures += expect("clipboard paste textinput",
        r["action"] == "paste" and input["text"] == "abc");
    var ctrl_str: map = map();
    set(ctrl_str, "kind", "key"); set(ctrl_str, "key", "ctrl+c");
    set(ctrl_str, "down", true);
    r = dk_event(state, nodes, ctrl_str);
    failures += expect("clipboard ctrl+c key form",
        r["action"] == "copy");

    # ---- textarea typing, ui checkbox click ----
    set(state, "focus", "area");
    set(area, "text", "hi");
    set(area, "cursor", 2);
    ev_key(state, nodes, "!");
    ev_key(state, nodes, "Return");
    ev_key(state, nodes, "x");
    failures += expect("textarea typing",
        area["text"] == "hi!\nx");
    ev_key(state, nodes, "BackSpace");
    failures += expect("textarea backspace", area["text"] == "hi!\n");
    r = ev_mouse(state, nodes, 20, 350, 1, true);
    failures += expect("ui checkbox delegated",
        check["checked"] == true and r["action"] == "changed:chk" and
        state["focus"] == "chk");

    # ---- invalid events refused, nothing mutated ----
    var bad_ev: map = map();
    set(bad_ev, "kind", "teleport");
    r = dk_event(state, nodes, bad_ev);
    failures += expect("invalid event kind",
        not r["ok"] and r["error"] == "invalid_event:teleport" and
        not r["changed"]);
    var bad_key: map = map();
    set(bad_key, "kind", "key"); set(bad_key, "down", true);
    r = dk_event(state, nodes, bad_key);
    failures += expect("invalid event missing key",
        not r["ok"] and r["error"] == "invalid_event:key");

    # ---- a11y ----
    let a11y: list = dk_a11y_tree(nodes);
    failures += expect("a11y tree shape",
        len(a11y) == len(nodes) and a11y[0]["role"] == "menubar" and
        a11y[0]["id"] == "menu" and a11y[0]["focusable"] == true and
        a11y[2]["role"] == "tree" and a11y[4]["role"] == "separator" and
        a11y[6]["role"] == "status" and
        a11y[6]["focusable"] == false and
        a11y[0]["state"]["selected"] == menubar["selected"]);
    failures += expect("a11y validate clean",
        len(dk_a11y_validate(nodes)) == 0);
    var dup_a: map = dk_statusbar("same", 0, 0, 100, "A");
    var dup_b: map = dk_statusbar("same", 0, 30, 100, "");
    var no_label: map = dk_groupbox("grp2", 0, 60, 100, 40, "");
    let errs: list = dk_a11y_validate(list(dup_a, dup_b, no_label));
    failures += expect("a11y validate errors",
        len(errs) == 3 and errs[0] == "duplicate_id:same" and
        errs[1] == "missing_label:same" and
        errs[2] == "missing_label:grp2");
    var focus_no_label: map = dk_textarea("ta2", 0, 0, 100, 60, "x");
    set(focus_no_label, "label", "");
    set(focus_no_label, "text", "");
    let errs2: list = dk_a11y_validate(list(focus_no_label));
    failures += expect("a11y focusable without label",
        len(errs2) == 2 and
        errs2[1] == "focusable_without_label:ta2");

    # ---- DPI scaling: copies, inputs intact, invalid factor ----
    let scaled: list = dk_dpi_scale(nodes, 2);
    failures += expect("dpi scale geometry",
        scaled[2]["x"] == tree["x"] * 2 and
        scaled[2]["w"] == tree["w"] * 2 and
        scaled[3]["y"] == table["y"] * 2);
    set(scaled[2]["items"][0], "label", "MUTATED");
    failures += expect("dpi copies are deep, input intact",
        tree["items"][0]["label"] == "node0" and
        scaled[2]["w"] != tree["w"]);
    let half: list = dk_dpi_scale(list(menubar), 0.5);
    failures += expect("dpi fractional rounding",
        half[0]["w"] == 150 and half[0]["h"] == 15);
    failures += expect("dpi invalid factor defined empty",
        len(dk_dpi_scale(nodes, 0)) == 0 and
        len(dk_dpi_scale(nodes, -1)) == 0);


    # ---- ptext/rrect rendering, text metrics, truncation ----
    failures += expect("render uses ptext and rrect, no 3x5 text",
        has_cmd_kind(rendered["value"], "ptext") and
        has_cmd_kind(rendered["value"], "rrect") and
        not has_cmd_kind(rendered["value"], "text"));
    failures += expect("text width classes conservative",
        dk_text_width("W", 14) >= 13.21 and
        dk_text_width("@", 14) >= 14.21 and
        dk_text_width("iii", 14) < dk_text_width("mmm", 14) and
        dk_text_width("Hello", 28) ==
            2 * dk_text_width("Hello", 14));
    let truncated: str = dk_truncate(
        "A very long label that cannot fit", 13, 70);
    failures += expect("truncate fits with ellipsis",
        dk_text_width(truncated, 13) <= 70 and
        slice(truncated, len(truncated) - 3, len(truncated)) ==
            "..." and
        dk_truncate("short", 13, 200) == "short" and
        dk_truncate("anything", 13, 0) == "");
    var long_bar: map = dk_toolbar("longbar", 0, 0, 120,
        list("An extremely long toolbar action name"));
    let long_render: map = dk_render(list(long_bar), light, "");
    var overflow: bool = false;
    var ci: int = 0;
    while (ci < len(long_render["value"])) {
        let cmd: list = long_render["value"][ci];
        if (cmd[0] == "ptext" and
            cmd[1] + dk_text_width(cmd[7], cmd[3]) > 120) {
            overflow = true;
        }
        ci = ci + 1;
    }
    failures += expect("rendered text never overflows its bar",
        long_render["ok"] and not overflow);

    # ---- themes: contrast verified numerically ----
    failures += expect("theme contrast all pairs pass",
        len(dk_theme_contrast_errors(light)) == 0 and
        len(dk_theme_contrast_errors(dark)) == 0 and
        len(dk_theme_contrast_errors(hc)) == 0 and
        dk_contrast_ratio(list(0, 0, 0), list(255, 255, 255)) > 20);
    var washed: map = dk_theme("light");
    set(washed, "text", list(200, 200, 200));
    failures += expect("low contrast theme flagged",
        len(dk_theme_contrast_errors(washed)) >= 3);

    # ---- nested layout: vbox/hbox flex, gap, padding, min/max ----
    var side: map = dk_tree("side", 0, 0, 10, 10, list("a"));
    var main_pane: map = dk_textarea("main_pane", 0, 0, 10, 10, "x");
    var row_box: map = dk_hbox("row_box", list(
        dk_minmax(dk_flex(side, 1), 100, 0, 160, 0),
        dk_flex(main_pane, 2)), dk_box_opts(10, 10));
    var screen: map = dk_vbox("screen", list(
        dk_menubar("top_menu", 0, 0, 10, list("File")),
        dk_flex(row_box, 1),
        dk_statusbar("bottom_status", 0, 0, 10, "Ready")),
        dk_box_opts(6, 0));
    let laid: map = dk_layout_checked(list(screen), 0, 0, 800, 600);
    failures += expect("layout nested flex geometry",
        laid["ok"] and len(laid["value"]) == 4 and
        side["x"] == 10 and side["w"] == 160 and
        main_pane["x"] == 180 and main_pane["w"] == 610 and
        row_box["y"] == 36 and row_box["h"] == 532 and
        side["h"] == 512);
    let laid_render: map = dk_render(list(screen), dark, "side");
    failures += expect("render accepts containers",
        laid_render["ok"] and
        has_cmd_text(laid_render["value"], "Ready"));
    var layout_state: map = dk_state_new();
    r = ev_key(layout_state, list(screen), "Tab");
    failures += expect("event tab through containers",
        r["ok"] and layout_state["focus"] == "top_menu");
    ev_key(layout_state, list(screen), "Tab");
    failures += expect("event tab reaches nested tree",
        layout_state["focus"] == "side");
    r = ev_mouse(layout_state, list(screen), 20, 60, 1, true);
    failures += expect("event drag arms inside container",
        layout_state["drag_id"] == "side");
    r = ev_mouse(layout_state, list(screen), 300, 100, 1, false);
    failures += expect("event drop inside container",
        r["action"] == "drop:side->main_pane");
    r = ev_wheel(layout_state, list(screen), 20, 60, 1);
    failures += expect("event wheel inside container ok", r["ok"]);

    # ---- grid layout with span and explicit placement ----
    var cell_a: map = dk_groupbox("cell_a", 0, 0, 10, 10, "A");
    var cell_b: map = dk_groupbox("cell_b", 0, 0, 10, 10, "B");
    var cell_c: map = dk_groupbox("cell_c", 0, 0, 10, 10, "C");
    var grid_box: map = dk_grid("grid_box", list(
        dk_span(cell_a, 2, 1), cell_b, cell_c), 2,
        dk_box_opts(10, 10));
    let grid_laid: map = dk_layout_checked(list(grid_box), 0, 0,
                                           410, 210);
    failures += expect("grid span geometry",
        grid_laid["ok"] and cell_a["x"] == 10 and
        cell_a["w"] == 390 and cell_b["y"] == 110 and
        cell_b["w"] == 190 and cell_c["x"] == 210);
    var bad_flex: map = dk_vbox("bad_flex", list(
        dk_flex(dk_groupbox("bf", 0, 0, 10, 10, "X"), -1)),
        dk_opts());
    failures += expect("layout negative flex defined error",
        dk_layout_checked(list(bad_flex), 0, 0, 100, 100)["error"] ==
            "invalid_layout:bf:flex" and
        len(dk_layout(list(bad_flex), 0, 0, 100, 100)) == 0);
    var bad_span: map = dk_grid("bad_span", list(
        dk_span(dk_groupbox("bs", 0, 0, 10, 10, "X"), 3, 1)), 2,
        dk_opts());
    failures += expect("layout span outside grid defined error",
        dk_layout_checked(list(bad_span), 0, 0, 100, 100)["error"] ==
            "invalid_layout:bs:span");
    var bad_children: map = dk_vbox("bad_children", "nope",
                                    dk_opts());
    failures += expect("layout children not list defined error",
        dk_layout_checked(list(bad_children), 0, 0, 100,
                          100)["error"] ==
            "invalid_layout:bad_children:children" and
        not dk_render(list(bad_children), light, "")["ok"]);
    var overlap: map = dk_grid("overlap", list(
        dk_place(dk_groupbox("o1", 0, 0, 10, 10, "A"), 0, 0),
        dk_place(dk_groupbox("o2", 0, 0, 10, 10, "B"), 0, 0)), 2,
        dk_opts());
    failures += expect("grid overlap defined error",
        dk_layout_checked(list(overlap), 0, 0, 100, 100)["error"] ==
            "invalid_layout:o2:overlap");

    # ---- accessibility: rich tree, audit, live region ----
    var slider: map = ui_slider("vol", 0, 0, 200, 36, "Volume",
                                30, 0, 100, 5)["value"];
    set(slider, "shortcut", "ctrl+u");
    var prog: map = ui_progress("prog", 0, 40, 200, 22, "Build",
                                0.72)["value"];
    var a11y_nodes: list = list(screen, slider, prog);
    let rich: list = dk_a11y_tree(a11y_nodes);
    failures += expect("a11y containers and focus order",
        rich[0]["role"] == "group" and rich[1]["role"] == "menubar" and
        rich[1]["focus_order"] == 1 and
        rich[2]["role"] == "group" and
        rich[3]["focus_order"] == 2);
    var vol_entry: map = rich[len(rich) - 2];
    var prog_entry: map = rich[len(rich) - 1];
    failures += expect("a11y slider value_text and shortcut",
        vol_entry["shortcut"] == "ctrl+u" and
        vol_entry["state"]["value"] == 30 and
        vol_entry["state"]["value_text"] == "30 of 100" and
        prog_entry["state"]["value_text"] == "72%" and
        prog_entry["focusable"] == false);
    failures += expect("a11y status live polite",
        rich[5]["role"] == "status" and rich[5]["live"] == "polite");
    let audit: map = dk_a11y_audit(a11y_nodes, washed);
    failures += expect("a11y audit contrast and shortcut warnings",
        len(audit["errors"]) >= 3 and
        len(audit["warnings"]) > 0);
    var live_state: map = dk_state_new();
    failures += expect("a11y announce live region",
        dk_a11y_announce(live_state, "Saved", "polite") and
        live_state["live_text"] == "Saved" and
        live_state["live_seq"] == 1 and
        dk_a11y_announce(live_state, "Error!", "assertive") and
        live_state["live_priority"] == "assertive" and
        live_state["live_seq"] == 2 and
        not dk_a11y_announce(live_state, "x", "loud") and
        live_state["live_text"] == "Error!");
    var dup_shortcut: list = list(
        dk_statusbar("d1", 0, 0, 100, "A"),
        dk_statusbar("d2", 0, 30, 100, "B"));
    set(dup_shortcut[0], "shortcut", "ctrl+s");
    set(dup_shortcut[1], "shortcut", "ctrl+s");
    failures += expect("a11y duplicate shortcut flagged",
        len(dk_a11y_validate(dup_shortcut)) == 1 and
        dk_a11y_validate(dup_shortcut)[0] ==
            "duplicate_shortcut:ctrl+s");


    # ---- hover, selection, disabled, read-only (audit fixes) ----
    var h_name: map = ui_textinput("hname", 0, 60, 200, 30,
                                   "abc def", "Nome", 40)["value"];
    var h_bar: map = dk_menubar("hbar", 0, 0, 400,
                                list("File", "Vista", "Aiuto"));
    dk_menubar_menus(h_bar, list(
        list("Nuovo\tCtrl+N", "-", "Esci"),
        list("Tema successivo"),
        list("Informazioni su NOD3 Studio con un nome lunghissimo\tF1")));
    var h_nodes: list = list(h_bar, h_name);
    var h_state: map = dk_state_new();
    ev_mouse(h_state, h_nodes, 20, 75, 0, false);
    let hover_on: str = h_state["ui_hover"];
    ev_mouse(h_state, h_nodes, 20, 15, 0, false);
    failures += expect("hover motion tracks and clears",
        hover_on == "hname" and h_state["ui_hover"] == "" and
        h_bar["hover_index"] == 0);
    ev_mouse(h_state, h_nodes, 390, 300, 0, false);
    failures += expect("hover clears on empty area",
        h_state["ui_hover"] == "" and h_bar["hover_index"] == -1);
    # Textinput selection: ctrl+a does not type, typing replaces.
    ev_mouse(h_state, h_nodes, 20, 75, 1, true);
    ev_mouse(h_state, h_nodes, 20, 75, 1, false);
    ev_ctrl(h_state, h_nodes, "a");
    failures += expect("textinput ctrl+a selects all",
        h_name["text"] == "abc def" and h_name["sel_anchor"] == 0 and
        h_name["cursor"] == 7);
    ev_key(h_state, h_nodes, "x");
    failures += expect("textinput typing replaces selection",
        h_name["text"] == "x" and h_name["sel_anchor"] == -1);
    # Click arms sel_anchor == cursor (drag selection); typing
    # must collapse it, or the first character becomes a
    # selection the next keystroke deletes (Ledger "-12.50"
    # lost its minus, 2026-12-15).
    var h_amt: map = ui_textinput("hamt", 0, 100, 200, 30,
                                  "", "Importo", 12)["value"];
    var h_amt_nodes: list = list(h_amt);
    var h_amt_state: map = dk_state_new();
    ev_mouse(h_amt_state, h_amt_nodes, 20, 115, 1, true);
    ev_mouse(h_amt_state, h_amt_nodes, 20, 115, 1, false);
    ev_key(h_amt_state, h_amt_nodes, "-");
    ev_key(h_amt_state, h_amt_nodes, "1");
    ev_key(h_amt_state, h_amt_nodes, "2");
    ev_key(h_amt_state, h_amt_nodes, ".");
    ev_key(h_amt_state, h_amt_nodes, "5");
    ev_key(h_amt_state, h_amt_nodes, "0");
    failures += expect("textinput click then type keeps first char",
        h_amt["text"] == "-12.50" and h_amt["sel_anchor"] == -1);
    var h_area: map = dk_textarea("harea", 0, 140, 300, 80, "");
    var h_area_nodes: list = list(h_area);
    var h_area_state: map = dk_state_new();
    ev_mouse(h_area_state, h_area_nodes, 20, 160, 1, true);
    ev_mouse(h_area_state, h_area_nodes, 20, 160, 1, false);
    ev_key(h_area_state, h_area_nodes, "a");
    ev_key(h_area_state, h_area_nodes, "b");
    ev_key(h_area_state, h_area_nodes, "Return");
    ev_key(h_area_state, h_area_nodes, "c");
    failures += expect("textarea click then type keeps first char",
        h_area["text"] == "ab\nc" and
        h_area["sel_anchor"] == -1);
    ev_ctrl(h_state, h_nodes, "v");
    failures += expect("textinput paste without selection inserts",
        h_name["text"] == "x");
    set(h_state, "clipboard", "ciao mondo");
    ev_ctrl(h_state, h_nodes, "a");
    ev_ctrl(h_state, h_nodes, "v");
    failures += expect("textinput paste replaces selection",
        h_name["text"] == "ciao mondo");
    ev_ctrl(h_state, h_nodes, "Left");
    let word_cursor: int = h_name["cursor"];
    ev_shift(h_state, h_nodes, "Right");
    failures += expect("textinput word jump and shift select",
        word_cursor == 5 and h_name["sel_anchor"] == 5 and
        h_name["cursor"] == 6);
    ev_ctrl(h_state, h_nodes, "c");
    failures += expect("clipboard copy takes textinput selection",
        h_state["clipboard"] == "m");
    # Read-only textarea: copy yes, edit/cut/paste refused.
    var ro: map = dk_textarea("ro", 0, 120, 300, 80, "log riga");
    set(ro, "read_only", true);
    var ro_nodes: list = list(ro);
    var ro_state: map = dk_state_new();
    ev_mouse(ro_state, ro_nodes, 30, 140, 1, true);
    ev_mouse(ro_state, ro_nodes, 30, 140, 1, false);
    ev_ctrl(ro_state, ro_nodes, "a");
    ev_ctrl(ro_state, ro_nodes, "c");
    let ro_cut: map = ev_ctrl(ro_state, ro_nodes, "x");
    ev_key(ro_state, ro_nodes, "z");
    ev_key(ro_state, ro_nodes, "BackSpace");
    failures += expect("textarea read-only refuses edits",
        ro["text"] == "log riga" and
        ro_state["clipboard"] == "log riga" and
        ro_cut["action"] == "readonly");
    # Disabled: no selection fill, no focus ring, muted text.
    var d_tree: map = dk_tree("dtree", 0, 0, 200, 90,
        list(tree_item("uno", 0, true), tree_item("due", 0, true)));
    set(d_tree, "disabled", true);
    set(d_tree, "selected", 0);
    let d_cmds: list = dk_render(list(d_tree), dark, "dtree")["value"];
    failures += expect("disabled tree muted, no sel fill or ring",
        count_rrect_color(d_cmds, dark["sel"]) == 0 and
        count_rrect_color(d_cmds, dark["accent"]) == 0);
    var d_btn: map = ui_label(ui_color(ui_node("button", 0, 0, 120, 34),
        light["panel2"][0], light["panel2"][1],
        light["panel2"][2]), "Ok", "dbtn");
    set(d_btn, "disabled", true);
    let d_btn_cmds: list = dk_render(list(d_btn), light, "")["value"];
    var dark_fill: bool = false;
    var di: int = 0;
    while (di < len(d_btn_cmds)) {
        if (d_btn_cmds[di][0] == "rrect" and
            d_btn_cmds[di][6] < 100) {
            dark_fill = true;
        }
        di = di + 1;
    }
    failures += expect("disabled light button not darkened",
        not dark_fill and
        ptext_color(d_btn_cmds, "Ok")[0] == light["muted"][0]);
    # Menu dropdown clamped inside the bar; separator hover
    # clears the command cursor.
    var m_state: map = dk_state_new();
    ev_mouse(m_state, h_nodes, dk_menu_item_x(h_bar, 2) + 10, 15,
             1, true);
    failures += expect("menu dropdown clamped to bar",
        dk_dropdown_x(h_bar) + dk_dropdown_w(h_bar) <= 400 and
        m_state["ui_hover"] == "");
    ev_mouse(m_state, h_nodes, dk_menu_item_x(h_bar, 0) + 10, 15,
             0, false);
    let sep_y: int = 30 + 4 + dk_menu_row_h() + 12;
    ev_mouse(m_state, h_nodes, dk_menu_item_x(h_bar, 0) + 30, sep_y,
             0, false);
    failures += expect("menu separator hover clears cursor",
        h_bar["menu_cursor"] == -1);
    # Dialog selected button: accent only while focused.
    var dlg2: map = dk_dialog("dlg2", 100, 80, 320, 180, "Titolo",
                              "Corpo", list("Annulla", "Chiudi"));
    set(dlg2, "open", true);
    set(dlg2, "selected", 1);
    let dlg_unfocused: list = dk_render(list(dlg2), dark,
                                         "other")["value"];
    let dlg_focused: list = dk_render(list(dlg2), dark,
                                       "dlg2")["value"];
    failures += expect("dialog button accent only when focused",
        count_rrect_color(dlg_unfocused, dark["accent"]) == 1 and
        count_rrect_color(dlg_focused, dark["accent"]) == 2);
    # Progress at 100%: percentage readable on the fill; bright
    # fills take dark text by real contrast.
    var full: map = ui_progress("full", 0, 0, 200, 22, "Build",
                                1.0)["value"];
    let full_cmds: list = dk_render(list(full), dark, "")["value"];
    let on_accent: list = ui_on_color(dark["accent"][0], dark["accent"][1], dark["accent"][2]);
    failures += expect("progress 100% label on fill contrast",
        ptext_color(full_cmds, "100%")[0] == on_accent[0] and
        ui_on_color(34, 197, 94)[0] < 100);
    # Listbox selected row stops before the scrollbar.
    var lb_items: list = list();
    var li: int = 0;
    while (li < 20) { push(lb_items, "item" + str(li)); li += 1; }
    var lb: map = ui_listbox("lb", 0, 0, 200, 110,
                             lb_items, 0, 5)["value"];
    set(lb, "selected", 0);
    let lb_cmds: list = dk_render(list(lb), dark, "")["value"];
    var sel_w: int = 0;
    var lb_i: int = 0;
    while (lb_i < len(lb_cmds)) {
        if (lb_cmds[lb_i][0] == "rrect" and
            lb_cmds[lb_i][6] == dark["sel"][0] and
            lb_cmds[lb_i][7] == dark["sel"][1]) {
            sel_w = lb_cmds[lb_i][3];
        }
        lb_i = lb_i + 1;
    }
    failures += expect("listbox selection clear of scrollbar",
        sel_w > 0 and sel_w <= 200 - 14);

    print("FAILURES", failures);
    return failures;
}
'''


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        src = pathlib.Path(tmp) / "desktop_unit_case.n3"
        src.write_text(UNIT)
        env = {**os.environ, "NOD3_HOME": str(ROOT)}
        p = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(src)],
            cwd=ROOT, env=env, text=True, capture_output=True,
            timeout=600)
    sys.stdout.write(p.stdout)
    sys.stderr.write(p.stderr)
    passed = sum(1 for line in p.stdout.splitlines()
                 if line.startswith("PASS "))
    failed = sum(1 for line in p.stdout.splitlines()
                 if line.startswith("FAIL "))
    print(f"desktop_unit: PASS {passed}/{passed + failed}")
    if p.returncode != 0 or failed or passed == 0:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
