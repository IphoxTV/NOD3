#!/usr/bin/env python3
"""Independent desktop scenarios (blocco C): menu, dialog, focus,
clipboard, drag&drop, a11y, DPI, invalid theme, plus toolbar,
split, tree/table scroll, ui mixing, constructor normalisation and
invalid event/node refusal.

One minimal NOD3 program imports std/desktop.n3 and runs every
scenario headless as data transitions, printing one PASS/FAIL line
per assertion; this wrapper counts them. A single program (not one
per scenario) because each distinct program recompiles the
desktop+ui import chain from scratch.

The module is built in parallel with this test, so the wrapper
waits for std/desktop.n3 to exist and stop changing size before
running (NOD3_DESKTOP_WAIT seconds, default 120; 0 = no wait).

Run: python3 tests/desktop_scenarios.py
"""
from __future__ import annotations

import os
import pathlib
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
DESKTOP = ROOT / "std" / "desktop.n3"

PROGRAM = r'''
import "std/desktop.n3";

fn expect(name: str, cond: bool) -> int {
    if (cond) { print("PASS", name); return 0; }
    print("FAIL", name);
    return 1;
}
fn near(a: num, b: num) -> bool { return abs(a - b) < 0.0001; }
fn has_str(items: list, want: str) -> bool {
    var i: int = 0;
    while (i < len(items)) {
        if (items[i] == want) { return true; }
        i = i + 1;
    }
    return false;
}
fn has_text_cmd(cmds: list, want: str) -> bool {
    var i: int = 0;
    while (i < len(cmds)) {
        if (cmds[i][0] == "ptext" and cmds[i][7] == want) {
            return true;
        }
        i = i + 1;
    }
    return false;
}
fn key(state: map, nodes: list, k: str) -> map {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", k); set(e, "down", true);
    return dk_event(state, nodes, e);
}
fn key_shift(state: map, nodes: list, k: str) -> map {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", k); set(e, "down", true);
    set(e, "shift", true);
    return dk_event(state, nodes, e);
}
fn key_ctrl(state: map, nodes: list, k: str) -> map {
    var e: map = map();
    set(e, "kind", "key"); set(e, "key", k); set(e, "down", true);
    set(e, "ctrl", true);
    return dk_event(state, nodes, e);
}
fn mouse(state: map, nodes: list, x: int, y: int, button: int,
         down: bool) -> map {
    var e: map = map();
    set(e, "kind", "mouse"); set(e, "x", x); set(e, "y", y);
    set(e, "button", button); set(e, "down", down);
    return dk_event(state, nodes, e);
}
fn wheel(state: map, nodes: list, x: int, y: int,
         delta: num) -> map {
    var e: map = map();
    set(e, "kind", "wheel"); set(e, "x", x); set(e, "y", y);
    set(e, "delta", delta);
    return dk_event(state, nodes, e);
}
fn table_rows() -> list {
    return list(list("a", "1"), list("b", "2"), list("c", "3"),
                list("d", "4"), list("e", "5"), list("f", "6"),
                list("g", "7"), list("h", "8"));
}
fn make_all() -> list {
    var nodes: list = list();
    push(nodes, dk_menubar("menu", 0, 0, 300,
                           list("File", "Edit", "View")));
    push(nodes, dk_toolbar("tools", 0, 24, 300,
                           list("New", "Open", "Save")));
    push(nodes, dk_tree("files", 0, 60, 200, 90,
                        list("src", "main", "docs")));
    push(nodes, dk_table("grid", 210, 60, 300, 110,
                         list("Name", "Size"), table_rows()));
    push(nodes, dk_split("split", 0, 160, 200, 80, 0.25, true));
    push(nodes, dk_dialog("dlg", 100, 180, 320, 180, "Confirm",
                          "Sure?", list("Cancel", "OK")));
    push(nodes, dk_statusbar("status", 0, 430, 510, "Ready"));
    push(nodes, dk_textarea("notes", 210, 180, 300, 90, "hello"));
    push(nodes, dk_groupbox("box", 0, 250, 200, 60, "Options"));
    return nodes;
}

fn scenario_theme_render() -> int {
    var f: int = 0;
    let light: map = dk_theme("light");
    let dark: map = dk_theme("dark");
    let hc: map = dk_theme("high_contrast");
    f = f + expect("theme_names_and_palettes",
        light["name"] == "light" and light["bg"][0] == 243 and
        dark["name"] == "dark" and dark["bg"][0] == 22 and
        hc["name"] == "high_contrast" and hc["bg"][0] == 0 and
        hc["text"][0] == 255 and hc["text"][1] == 255);
    var nodes: list = make_all();
    let frame: map = dk_render(nodes, light, "files");
    f = f + expect("render_all_kinds_ok",
        frame["ok"] and frame["value"][0][0] == "clear" and
        frame["value"][0][1] == 243 and
        has_text_cmd(frame["value"], "File") and
        has_text_cmd(frame["value"], "Ready") and
        has_text_cmd(frame["value"], "Confirm"));
    let cmds: list = frame["value"];
    let ring: list = cmds[len(cmds) - 1];
    f = f + expect("render_focus_ring_visible",
        ring[0] == "rbox" and ring[1] == 1 and ring[2] == 60 and
        ring[3] == 198 and ring[4] == 22 and ring[5] == 4 and
        ring[6] == 2 and ring[7] == 11 and ring[8] == 87 and
        ring[9] == 208);
    let dark_frame: map = dk_render(nodes, dark, "");
    let hc_frame: map = dk_render(nodes, hc, "");
    f = f + expect("render_dark_and_high_contrast_clear",
        dark_frame["ok"] and dark_frame["value"][0][1] == 22 and
        dark_frame["value"][0][3] == 30 and
        hc_frame["ok"] and hc_frame["value"][0][1] == 0 and
        hc_frame["value"][0][2] == 0 and
        hc_frame["value"][0][3] == 0);
    set(ui_find(nodes, "dlg"), "open", false);
    let closed: map = dk_render(nodes, light, "");
    f = f + expect("render_closed_dialog_draws_nothing",
        closed["ok"] and
        not has_text_cmd(closed["value"], "Confirm"));
    let bogus: map = dk_theme("bogus");
    let bad_frame: map = dk_render(nodes, bogus, "");
    f = f + expect("theme_invalid_name_defined_error",
        bogus["error"] == "unknown_theme:bogus" and
        bogus["name"] == "bogus" and not bad_frame["ok"] and
        bad_frame["error"] == "unknown_theme:bogus" and
        bad_frame["value"] == nil);
    var mutated: map = dk_theme("light");
    set(mutated, "bg", list(999, 0, 0));
    let mut_frame: map = dk_render(nodes, mutated, "");
    f = f + expect("theme_invalid_colour_refused",
        not mut_frame["ok"] and
        mut_frame["error"] == "invalid_theme:bg");
    set(ui_find(nodes, "files"), "selected", 99);
    let node_frame: map = dk_render(nodes, light, "");
    f = f + expect("render_invalid_node_refused_whole",
        not node_frame["ok"] and node_frame["value"] == nil and
        node_frame["error"] == "invalid_desktop_node:files:items");
    return f;
}

fn scenario_constructors() -> int {
    var f: int = 0;
    let bar: map = dk_menubar("menu", 0, 0, 10, list("File"));
    f = f + expect("ctor_menubar_min_width_fixed_height",
        bar["w"] == 40 and bar["h"] == 30 and
        bar["kind"] == "dk_menubar" and bar["selected"] == 0);
    f = f + expect("ctor_split_ratio_clamped",
        near(dk_split("s", 0, 0, 100, 50, 2, true)["ratio"], 0.95)
        and near(dk_split("s", 0, 0, 100, 50, -1, false)["ratio"],
                 0.05));
    let grid: map = dk_table("grid", 0, 0, 200, 100,
        list("A", "B"),
        list(list("only"), list("a", "b", "c"), list(7, true)));
    f = f + expect("ctor_table_rows_padded_truncated_stringified",
        len(grid["rows"][0]) == 2 and grid["rows"][0][1] == "" and
        len(grid["rows"][1]) == 2 and grid["rows"][2][0] == "7");
    var item: map = map();
    set(item, "label", "src"); set(item, "depth", -3);
    set(item, "expanded", true);
    let tree: map = dk_tree("files", 0, 0, 200, 90, list(item, 42));
    f = f + expect("ctor_tree_items_normalised",
        tree["items"][0]["depth"] == 0 and
        tree["items"][0]["expanded"] == true and
        tree["items"][1]["label"] == "42");
    let notes: map = dk_textarea("notes", 0, 0, 200, 90, "hello");
    let dlg: map = dk_dialog("dlg", 0, 0, 320, 180, "T", "B",
                             list("OK"));
    let status: map = dk_statusbar("status", 0, 0, 200, "Ready");
    f = f + expect("ctor_defaults_cursor_dialog_status",
        notes["cursor"] == 5 and dlg["open"] == true and
        dlg["selected"] == 0 and status["focusable"] == false and
        status["h"] == 26);
    return f;
}

fn scenario_focus() -> int {
    var f: int = 0;
    var nodes: list = list();
    push(nodes, dk_menubar("menu", 0, 0, 300, list("File", "Edit")));
    push(nodes, dk_tree("files", 0, 24, 200, 90,
                        list("src", "docs")));
    push(nodes, dk_statusbar("status", 0, 120, 500, "Ready"));
    push(nodes, dk_groupbox("box", 0, 150, 200, 60, "Options"));
    push(nodes, dk_textarea("notes", 210, 24, 300, 90, "hi"));
    var state: map = dk_state_new();
    key(state, nodes, "Tab");
    f = f + expect("focus_tab_first", state["focus"] == "menu");
    key(state, nodes, "Tab");
    f = f + expect("focus_tab_next", state["focus"] == "files");
    key(state, nodes, "Tab");
    f = f + expect("focus_tab_skips_status_and_groupbox",
        state["focus"] == "notes");
    key(state, nodes, "Tab");
    f = f + expect("focus_tab_wraps", state["focus"] == "menu");
    key_shift(state, nodes, "Tab");
    f = f + expect("focus_shift_tab_backwards",
        state["focus"] == "notes");
    key(state, nodes, "ShiftTab");
    f = f + expect("focus_shifttab_named_key",
        state["focus"] == "files");
    set(ui_find(nodes, "files"), "disabled", true);
    set(state, "focus", "menu");
    key(state, nodes, "Tab");
    f = f + expect("focus_tab_skips_disabled",
        state["focus"] == "notes");
    mouse(state, nodes, 10, 130, 1, true);
    f = f + expect("focus_click_statusbar_does_not_focus",
        state["focus"] == "notes");
    mouse(state, nodes, 10, 160, 1, true);
    f = f + expect("focus_click_groupbox_does_not_focus",
        state["focus"] == "notes");
    mouse(state, nodes, 220, 40, 1, true);
    f = f + expect("focus_click_textarea_focuses",
        state["focus"] == "notes");
    return f;
}

fn scenario_menu_toolbar() -> int {
    var f: int = 0;
    var menu: map = dk_menubar("menu", 0, 0, 300,
                               list("File", "Edit", "View"));
    var tools: map = dk_toolbar("tools", 0, 200, 300,
                                list("New", "Open", "Save"));
    var nodes: list = list(menu, tools);
    var state: map = dk_state_new();
    var r: map = mouse(state, nodes, 80, 12, 1, true);
    f = f + expect("menu_click_title_opens_dropdown",
        r["ok"] and r["action"] == "" and menu["open"] == true and
        menu["selected"] == 1 and state["menu_open"] == "menu" and
        state["focus"] == "menu");
    r = mouse(state, nodes, 110, 87, 1, true);
    f = f + expect("menu_click_dropdown_row_chooses",
        r["action"] == "menu:View" and menu["open"] == false and
        state["menu_open"] == "" and menu["selected"] == 1);
    key(state, nodes, "Return");
    f = f + expect("menu_keyboard_return_opens",
        menu["open"] == true and state["menu_open"] == "menu");
    key(state, nodes, "Down");
    f = f + expect("menu_keyboard_down_moves_command_cursor",
        menu["selected"] == 1 and menu["menu_cursor"] == 1 and
        menu["open"] == true);
    r = key(state, nodes, "Return");
    f = f + expect("menu_keyboard_return_chooses",
        r["action"] == "menu:Edit" and menu["open"] == false);
    key(state, nodes, "Return");
    r = key(state, nodes, "Escape");
    f = f + expect("menu_escape_closes_without_action",
        r["action"] == "" and menu["open"] == false and
        state["menu_open"] == "");
    r = mouse(state, nodes, 150, 214, 1, true);
    f = f + expect("toolbar_click_item_action",
        r["action"] == "toolbar:Open" and tools["selected"] == 1 and
        state["focus"] == "tools");
    key(state, nodes, "Right");
    r = key(state, nodes, "Return");
    f = f + expect("toolbar_keyboard_right_and_return",
        r["action"] == "toolbar:Save" and tools["selected"] == 2);
    return f;
}

fn scenario_dialog() -> int {
    var f: int = 0;
    var files: map = dk_tree("files", 0, 0, 200, 100,
                             list("src", "docs"));
    var dlg: map = dk_dialog("dlg", 100, 120, 320, 180, "Confirm",
                             "Sure?", list("Cancel", "OK"));
    var nodes: list = list(files, dlg);
    var state: map = dk_state_new();
    key(state, nodes, "Tab");
    key(state, nodes, "Tab");
    f = f + expect("dialog_tab_reaches_dialog",
        state["focus"] == "dlg");
    key(state, nodes, "Tab");
    f = f + expect("dialog_not_modal_tab_leaves",
        state["focus"] == "files");
    set(state, "focus", "dlg");
    key(state, nodes, "Right");
    f = f + expect("dialog_right_moves_button",
        dlg["selected"] == 1);
    key(state, nodes, "Left");
    f = f + expect("dialog_left_moves_button_back",
        dlg["selected"] == 0);
    var r: map = mouse(state, nodes, 330, 275, 1, true);
    f = f + expect("dialog_click_ok_button",
        r["action"] == "dialog:OK" and dlg["open"] == false and
        state["dialog"] == "" and state["focus"] == "");
    set(dlg, "open", true); set(dlg, "selected", 0);
    set(state, "focus", "dlg");
    r = key(state, nodes, "Return");
    f = f + expect("dialog_keyboard_return_chooses",
        r["action"] == "dialog:Cancel" and dlg["open"] == false);
    set(dlg, "open", true);
    set(state, "focus", "dlg");
    r = key(state, nodes, "Escape");
    f = f + expect("dialog_escape_closes_without_action",
        r["action"] == "" and dlg["open"] == false and
        state["dialog"] == "");
    return f;
}

fn scenario_split_tree_table() -> int {
    var f: int = 0;
    var split: map = dk_split("split", 0, 0, 200, 80, 0.25, true);
    var nodes: list = list(split);
    var state: map = dk_state_new();
    mouse(state, nodes, 150, 40, 1, true);
    f = f + expect("split_mouse_down_starts_drag_at_pointer",
        near(split["ratio"], 0.75) and state["drag_id"] == "split"
        and state["drag_payload"] == "split");
    mouse(state, nodes, 170, 40, 0, false);
    f = f + expect("split_drag_motion_moves_ratio",
        near(split["ratio"], 0.85));
    mouse(state, nodes, 170, 40, 1, false);
    f = f + expect("split_drag_release_ends",
        state["drag_id"] == "" and state["drag_payload"] == "");
    set(state, "focus", "split");
    key(state, nodes, "Left");
    f = f + expect("split_keyboard_left_step",
        near(split["ratio"], 0.80));
    var i: int = 0;
    while (i < 10) { key(state, nodes, "Right"); i = i + 1; }
    f = f + expect("split_keyboard_ratio_clamped",
        near(split["ratio"], 0.95));

    var files: map = dk_tree("files", 0, 0, 200, 90,
        list("src", "main", "docs", "test"));
    var grid: map = dk_table("grid", 210, 0, 300, 110,
                             list("Name", "Size"), table_rows());
    var nodes2: list = list(files, grid);
    var state2: map = dk_state_new();
    set(state2, "focus", "files");
    key(state2, nodes2, "Down");
    f = f + expect("tree_down_moves_selection",
        files["selected"] == 1);
    key(state2, nodes2, "Right");
    f = f + expect("tree_right_expands",
        files["items"][1]["expanded"] == true);
    key(state2, nodes2, "Left");
    f = f + expect("tree_left_collapses",
        files["items"][1]["expanded"] == false);
    key(state2, nodes2, "End");
    f = f + expect("tree_end_last", files["selected"] == 3);
    key(state2, nodes2, "Home");
    f = f + expect("tree_home_first", files["selected"] == 0);
    wheel(state2, nodes2, 250, 50, 2);
    f = f + expect("table_wheel_scrolls_down",
        grid["scroll"] == 2 and state2["scroll"] == 2);
    wheel(state2, nodes2, 250, 50, -5);
    f = f + expect("table_wheel_clamps_at_top",
        grid["scroll"] == 0);
    wheel(state2, nodes2, 250, 50, 99);
    f = f + expect("table_wheel_clamps_at_bottom",
        grid["scroll"] == 5);
    set(state2, "focus", "grid");
    key(state2, nodes2, "End");
    f = f + expect("table_end_scrolls_selection_visible",
        grid["selected"] == 7 and grid["scroll"] == 5);
    key(state2, nodes2, "PageUp");
    f = f + expect("table_pageup_by_visible_page",
        grid["selected"] == 4 and grid["scroll"] == 4);
    var r: map = mouse(state2, nodes2, 250, 10, 1, true);
    f = f + expect("table_header_click_sorts_no_drag",
        r["action"] == "sorted:grid:0:asc" and
        grid["selected"] == 4 and state2["drag_id"] == "");
    return f;
}

fn scenario_clipboard() -> int {
    var f: int = 0;
    var notes: map = dk_textarea("notes", 0, 0, 300, 90, "hello");
    var input: map = ui_textinput("input", 0, 100, 200, 26, "xy",
                                  "", 5)["value"];
    var files: map = dk_tree("files", 0, 140, 200, 90,
                             list("src", "docs"));
    var nodes: list = list(notes, input, files);
    var state: map = dk_state_new();
    set(state, "focus", "notes");
    var r: map = key_ctrl(state, nodes, "c");
    f = f + expect("clipboard_copy_whole_textarea",
        r["action"] == "copy" and state["clipboard"] == "hello" and
        notes["text"] == "hello");
    r = key_ctrl(state, nodes, "x");
    f = f + expect("clipboard_cut_clears_textarea",
        r["action"] == "cut" and state["clipboard"] == "hello" and
        notes["text"] == "" and notes["cursor"] == 0);
    r = key_ctrl(state, nodes, "v");
    f = f + expect("clipboard_paste_at_cursor",
        r["action"] == "paste" and notes["text"] == "hello" and
        notes["cursor"] == 5);
    key(state, nodes, "!");
    f = f + expect("textarea_typing_inserts",
        notes["text"] == "hello!");
    key(state, nodes, "BackSpace");
    key(state, nodes, "Return");
    f = f + expect("textarea_backspace_and_return",
        notes["text"] == "hello\n" and notes["cursor"] == 6);
    set(state, "clipboard", "abcdefgh");
    set(state, "focus", "input");
    r = key_ctrl(state, nodes, "v");
    f = f + expect("clipboard_paste_textinput_truncates_max_len",
        r["action"] == "paste" and input["text"] == "xyabc" and
        input["cursor"] == 5);
    key_ctrl(state, nodes, "c");
    r = key_ctrl(state, nodes, "x");
    f = f + expect("clipboard_textinput_copy_and_cut",
        r["action"] == "cut" and state["clipboard"] == "xyabc" and
        input["text"] == "");
    set(state, "focus", "files");
    r = key_ctrl(state, nodes, "c");
    f = f + expect("clipboard_ctrl_c_on_non_text_is_noop",
        r["action"] == "" and state["clipboard"] == "xyabc");
    set(state, "focus", "notes");
    set(state, "clipboard", "Z");
    r = key(state, nodes, "ctrl+v");
    f = f + expect("clipboard_named_ctrl_key_form",
        r["action"] == "paste" and
        slice(notes["text"], len(notes["text"]) - 1,
              len(notes["text"])) == "Z");
    return f;
}

fn scenario_dragdrop() -> int {
    var f: int = 0;
    var files: map = dk_tree("files", 0, 0, 200, 90,
                             list("src", "main", "docs"));
    var grid: map = dk_table("grid", 210, 0, 300, 110,
                             list("Name", "Size"), table_rows());
    var status: map = dk_statusbar("status", 0, 120, 510, "Ready");
    var nodes: list = list(files, grid, status);
    var state: map = dk_state_new();
    mouse(state, nodes, 50, 23, 1, true);
    f = f + expect("dragdrop_tree_row_arms_drag",
        files["selected"] == 1 and state["drag_id"] == "files" and
        state["drag_payload"] == "main");
    var r: map = mouse(state, nodes, 250, 50, 0, false);
    f = f + expect("dragdrop_motion_keeps_drag",
        r["action"] == "" and state["drag_id"] == "files");
    r = mouse(state, nodes, 250, 50, 1, false);
    f = f + expect("dragdrop_drop_on_other_node",
        r["action"] == "drop:files->grid" and
        state["drag_id"] == "" and state["drag_payload"] == "main");
    mouse(state, nodes, 250, 31, 1, true);
    f = f + expect("dragdrop_table_row_payload_joined",
        state["drag_id"] == "grid" and
        state["drag_payload"] == "a,1");
    r = mouse(state, nodes, 600, 400, 1, false);
    f = f + expect("dragdrop_release_on_empty_cancels",
        r["action"] == "" and state["drag_id"] == "" and
        state["drag_payload"] == "");
    mouse(state, nodes, 50, 5, 1, true);
    r = mouse(state, nodes, 50, 5, 1, false);
    f = f + expect("dragdrop_release_on_source_cancels",
        r["action"] == "" and state["drag_id"] == "" and
        state["drag_payload"] == "");
    mouse(state, nodes, 50, 5, 1, true);
    r = mouse(state, nodes, 10, 130, 1, false);
    f = f + expect("dragdrop_target_any_id_caller_filters",
        r["action"] == "drop:files->status" and
        state["drag_payload"] == "src");
    return f;
}

fn scenario_a11y() -> int {
    var f: int = 0;
    var nodes: list = make_all();
    f = f + expect("a11y_validate_clean_screen",
        len(dk_a11y_validate(nodes)) == 0);
    let tree: list = dk_a11y_tree(nodes);
    f = f + expect("a11y_tree_roles_in_order",
        len(tree) == 9 and tree[0]["role"] == "menubar" and
        tree[1]["role"] == "toolbar" and
        tree[2]["role"] == "tree" and
        tree[3]["role"] == "table" and
        tree[4]["role"] == "separator" and
        tree[5]["role"] == "dialog" and
        tree[6]["role"] == "status" and
        tree[7]["role"] == "textbox" and
        tree[8]["role"] == "group");
    f = f + expect("a11y_tree_labels_focusable_state",
        len(tree[0]["label"]) > 0 and len(tree[7]["label"]) > 0 and
        tree[6]["focusable"] == false and
        tree[7]["focusable"] == true and
        tree[5]["state"]["open"] == true and
        tree[2]["state"]["selected"] == 0);
    var bad_notes: map = dk_textarea("notes", 0, 300, 200, 90, "");
    set(bad_notes, "label", "");
    var bad: list = list();
    push(bad, dk_tree("", 0, 0, 200, 90, list("a")));
    push(bad, dk_table("grid", 0, 100, 200, 90, list("A"),
                       list(list("1"))));
    push(bad, dk_table("grid", 0, 200, 200, 90, list("A"),
                       list(list("2"))));
    push(bad, dk_groupbox("box", 0, 300, 200, 60, ""));
    push(bad, bad_notes);
    let errors: list = dk_a11y_validate(bad);
    f = f + expect("a11y_validate_missing_and_duplicate_id",
        has_str(errors, "missing_id:0") and
        has_str(errors, "duplicate_id:grid"));
    f = f + expect("a11y_validate_missing_labels",
        has_str(errors, "missing_label:box") and
        has_str(errors, "missing_label:notes") and
        has_str(errors, "focusable_without_label:notes"));
    var deco: list = list(ui_node("rect", 0, 0, 10, 10));
    f = f + expect("a11y_decorative_rect_exempt_presentation",
        len(dk_a11y_validate(deco)) == 0 and
        dk_a11y_tree(deco)[0]["role"] == "presentation");
    return f;
}

fn scenario_dpi() -> int {
    var f: int = 0;
    var files: map = dk_tree("files", 10, 20, 201, 91,
                             list("src", "docs"));
    var menu: map = dk_menubar("menu", 0, 0, 300, list("File"));
    var nodes: list = list(files, menu);
    var scaled: list = dk_dpi_scale(nodes, 1.5);
    f = f + expect("dpi_scale_geometry_rounded",
        scaled[0]["x"] == 15 and scaled[0]["y"] == 30 and
        scaled[0]["w"] == 302 and scaled[0]["h"] == 137);
    f = f + expect("dpi_scale_originals_unmutated",
        files["x"] == 10 and files["w"] == 201 and
        files["h"] == 91);
    var item: map = scaled[0]["items"][0];
    set(item, "label", "changed");
    f = f + expect("dpi_scale_deep_copy_nested",
        files["items"][0]["label"] == "src");
    f = f + expect("dpi_scale_nonpositive_factor_empty",
        len(dk_dpi_scale(nodes, 0)) == 0 and
        len(dk_dpi_scale(nodes, -2)) == 0);
    var doubled: list = dk_dpi_scale(nodes, 2);
    f = f + expect("dpi_scale_fixed_heights_scale_too",
        doubled[1]["h"] == 60 and doubled[1]["w"] == 600);
    return f;
}

fn scenario_ui_mix_and_invalid() -> int {
    var f: int = 0;
    var cb: map = ui_checkbox("cb", 0, 0, 160, 22, "SOUND",
                              false)["value"];
    var status: map = dk_statusbar("status", 0, 30, 300, "Ready");
    var nodes: list = list(cb, status);
    var state: map = dk_state_new();
    let frame: map = dk_render(nodes, dk_theme("light"), "cb");
    f = f + expect("ui_mix_render_ok", frame["ok"]);
    var r: map = mouse(state, nodes, 15, 11, 1, true);
    f = f + expect("ui_mix_checkbox_click_delegated",
        r["action"] == "changed:cb" and cb["checked"] == true and
        state["focus"] == "cb");

    var menu: map = dk_menubar("menu", 0, 0, 300, list("File"));
    var nodes2: list = list(menu);
    var state2: map = dk_state_new();
    set(state2, "focus", "menu");
    var e: map = map();
    set(e, "kind", "bogus");
    r = dk_event(state2, nodes2, e);
    f = f + expect("invalid_event_kind_refused",
        not r["ok"] and r["error"] == "invalid_event:bogus" and
        state2["focus"] == "menu");
    e = map();
    set(e, "kind", "key"); set(e, "key", ""); set(e, "down", true);
    r = dk_event(state2, nodes2, e);
    f = f + expect("invalid_event_empty_key_refused",
        not r["ok"] and r["error"] == "invalid_event:key");
    e = map();
    set(e, "kind", "mouse"); set(e, "x", "left");
    set(e, "y", 1); set(e, "button", 1); set(e, "down", true);
    r = dk_event(state2, nodes2, e);
    f = f + expect("invalid_event_mouse_x_type_refused",
        not r["ok"] and r["error"] == "invalid_event:x");
    set(menu, "selected", 99);
    r = key(state2, nodes2, "Tab");
    f = f + expect("invalid_node_event_refused_unmutated",
        not r["ok"] and
        r["error"] == "invalid_desktop_node:menu:items" and
        state2["focus"] == "menu");
    return f;
}


fn scenario_layout_a11y() -> int {
    var f: int = 0;
    var side: map = dk_tree("side", 0, 0, 10, 10, list("src"));
    var editor: map = dk_textarea("editor", 0, 0, 10, 10, "code");
    var body: map = dk_hbox("body", list(
        dk_minmax(dk_flex(side, 1), 120, 0, 200, 0),
        dk_flex(editor, 3)), dk_box_opts(8, 8));
    var root: map = dk_vbox("root", list(
        dk_menubar("menu", 0, 0, 10, list("File", "Edit")),
        dk_flex(body, 1),
        dk_statusbar("status", 0, 0, 10, "Ready")), dk_opts());
    let laid: map = dk_layout_checked(list(root), 0, 0, 1000, 700);
    f = f + expect("layout_nested_flex_minmax",
        laid["ok"] and side["w"] == 200 and editor["x"] == 216 and
        editor["w"] == 776 and body["h"] == 644);
    let frame: map = dk_render(list(root), dk_theme("dark"), "side");
    f = f + expect("layout_render_containers_ptext",
        frame["ok"] and has_text_cmd(frame["value"], "Ready") and
        has_text_cmd(frame["value"], "File"));
    var state: map = dk_state_new();
    key(state, list(root), "Tab");
    key(state, list(root), "Tab");
    f = f + expect("layout_focus_traverses_containers",
        state["focus"] == "side");
    mouse(state, list(root), 20, 50, 1, true);
    var r: map = mouse(state, list(root), 400, 100, 1, false);
    f = f + expect("layout_dragdrop_through_containers",
        r["action"] == "drop:side->editor");
    var a: map = dk_groupbox("a", 0, 0, 10, 10, "A");
    var b: map = dk_groupbox("b", 0, 0, 10, 10, "B");
    var grid: map = dk_grid("grid", list(dk_span(a, 2, 1), b), 2,
                            dk_box_opts(10, 0));
    f = f + expect("layout_grid_span",
        dk_layout_checked(list(grid), 0, 0, 410, 210)["ok"] and
        a["w"] == 410 and b["y"] == 110 and b["w"] == 200);
    var bad: map = dk_hbox("bad", list(
        dk_flex(dk_groupbox("x", 0, 0, 10, 10, "X"), -2)),
        dk_opts());
    f = f + expect("layout_invalid_flex_defined",
        dk_layout_checked(list(bad), 0, 0, 100, 100)["error"] ==
            "invalid_layout:x:flex");
    f = f + expect("a11y_rich_tree_containers",
        dk_a11y_tree(list(root))[0]["role"] == "group" and
        dk_a11y_tree(list(root))[3]["focus_order"] == 2 and
        dk_a11y_tree(list(root))[5]["live"] == "polite");
    f = f + expect("a11y_contrast_builtin_themes",
        len(dk_theme_contrast_errors(dk_theme("light"))) == 0 and
        len(dk_theme_contrast_errors(dk_theme("dark"))) == 0 and
        len(dk_theme_contrast_errors(
            dk_theme("high_contrast"))) == 0);
    var live_state: map = dk_state_new();
    f = f + expect("a11y_announce_live_region",
        dk_a11y_announce(live_state, "Build done", "polite") and
        dk_a11y_live(live_state)["text"] == "Build done" and
        dk_a11y_live(live_state)["seq"] == 1);
    f = f + expect("text_truncation_never_overflows",
        dk_text_width(dk_truncate("WWWW WWWW WWWW", 13, 60),
                      13) <= 60 and
        dk_text_width("W", 14) >= 13.21);
    return f;
}

fn ux_tree_item(label: str, depth: int, expanded: bool,
                branch: bool) -> map {
    var m: map = map();
    set(m, "label", label);
    set(m, "depth", depth);
    set(m, "expanded", expanded);
    set(m, "branch", branch);
    return m;
}
fn scenario_desktop_ux() -> int {
    var f: int = 0;
    # Per-title menu commands with shortcuts and separators.
    var menu: map = dk_menubar("menu", 0, 0, 400,
                               list("File", "Edit"));
    dk_menubar_menus(menu, list(
        list("New\tCtrl+N", "-", "Open\tCtrl+O"),
        list("Copy\tCtrl+C", "Paste\tCtrl+V")));
    var nodes: list = list(menu);
    var state: map = dk_state_new();
    mouse(state, nodes, 20, 15, 1, true);
    f = f + expect("menu_commands_open_cursor_first",
        menu["open"] == true and menu["menu_cursor"] == 0);
    key(state, nodes, "Down");
    f = f + expect("menu_commands_down_skips_separator",
        menu["menu_cursor"] == 2);
    var frame: map = dk_render(nodes, dk_theme("dark"), "menu");
    f = f + expect("menu_commands_render_shortcut",
        frame["ok"] and has_text_cmd(frame["value"], "Open") and
        has_text_cmd(frame["value"], "Ctrl+O"));
    var r: map = key(state, nodes, "Return");
    f = f + expect("menu_commands_choose_label_only",
        r["action"] == "menu:Open" and menu["open"] == false);
    mouse(state, nodes, 20, 15, 1, true);
    mouse(state, nodes, 80, 15, 0, false);
    f = f + expect("menu_hover_switches_title",
        menu["selected"] == 1 and menu["open"] == true);
    mouse(state, nodes, 80, 15, 1, true);
    f = f + expect("menu_click_open_title_closes",
        menu["open"] == false);
    var bad_menu: map = dk_menubar("bad", 0, 0, 200,
                                   list("File", "Edit"));
    dk_menubar_menus(bad_menu, list(list("New")));
    f = f + expect("menu_commands_invalid_shape_refused",
        not dk_render(list(bad_menu), dk_theme("dark"),
                      "")["ok"]);
    # Tree branches hide descendants; leaves have no toggle.
    var tree: map = dk_tree("tree", 0, 60, 240, 200, list(
        ux_tree_item("root", 0, true, true),
        ux_tree_item("src", 1, true, true),
        ux_tree_item("main.n3", 2, false, false),
        ux_tree_item("editor.n3", 2, false, false),
        ux_tree_item("docs", 1, false, true),
        ux_tree_item("guide.md", 2, false, false),
        ux_tree_item("readme.md", 1, false, false)));
    var tnodes: list = list(tree);
    var tstate: map = dk_state_new();
    f = f + expect("tree_collapsed_branch_hides_children",
        len(dk_tree_visible(tree)) == 6);
    set(tstate, "focus", "tree");
    set(tree, "selected", 3);
    key(tstate, tnodes, "Down");
    f = f + expect("tree_down_skips_hidden",
        tree["selected"] == 4);
    set(tree, "selected", 2);
    key(tstate, tnodes, "Left");
    f = f + expect("tree_left_leaf_goes_parent",
        tree["selected"] == 1);
    key(tstate, tnodes, "Right");
    f = f + expect("tree_right_expanded_goes_child",
        tree["selected"] == 2);
    mouse(tstate, tnodes, 30, 60 + 33, 1, true);
    f = f + expect("tree_marker_collapse_hides_and_fixes",
        tree["items"][1]["expanded"] == false and
        len(dk_tree_visible(tree)) == 4 and
        tree["selected"] == 1);
    key(tstate, tnodes, "e");
    f = f + expect("tree_type_ahead_skips_hidden",
        tree["selected"] == 1);
    # Table weighted columns, numeric sort, type-ahead.
    var grid: map = dk_table("grid", 0, 300, 400, 110,
        list("Name", "Size"), list(
            list("main.n3", "12,4 KB"),
            list("editor.n3", "18,1 KB"),
            list("theme.n3", "5,8 KB"),
            list("ledger.png", "1,7 MB")));
    dk_table_weights(grid, list(3, 1));
    f = f + expect("table_weighted_columns",
        dk_table_col_x(grid, 1) == 300 and
        dk_table_col_w(grid, 0) == 300);
    var gnodes: list = list(grid);
    var gstate: map = dk_state_new();
    r = mouse(gstate, gnodes, 320, 313, 1, true);
    f = f + expect("table_sort_numeric_sizes",
        r["action"] == "sorted:grid:1:asc" and
        grid["rows"][0][0] == "theme.n3" and
        grid["rows"][3][0] == "ledger.png");
    r = mouse(gstate, gnodes, 320, 313, 1, true);
    f = f + expect("table_sort_toggles_direction",
        r["action"] == "sorted:grid:1:desc" and
        grid["rows"][0][0] == "ledger.png");
    set(gstate, "focus", "grid");
    key(gstate, gnodes, "e");
    f = f + expect("table_type_ahead",
        grid["rows"][grid["selected"]][0] == "editor.n3");
    # Fractional wheel deltas accumulate to whole rows.
    set(grid, "scroll", 0);
    wheel(gstate, gnodes, 100, 360, 0.4);
    wheel(gstate, gnodes, 100, 360, 0.4);
    f = f + expect("wheel_fractional_accumulates",
        grid["scroll"] == 0);
    wheel(gstate, gnodes, 100, 360, 0.4);
    f = f + expect("wheel_fractional_steps_at_one",
        grid["scroll"] == 1);
    # Textarea selection, line movement, drag-select, caret.
    var area: map = dk_textarea("area", 0, 500, 300, 110,
                                "abc\ndefgh\nij");
    var anodes: list = list(area);
    var astate: map = dk_state_new();
    set(astate, "focus", "area");
    set(area, "cursor", 6);
    key(astate, anodes, "Up");
    f = f + expect("textarea_up_keeps_column",
        area["cursor"] == 2);
    key(astate, anodes, "Down");
    key(astate, anodes, "Home");
    f = f + expect("textarea_home_is_line_start",
        area["cursor"] == 4);
    key(astate, anodes, "End");
    f = f + expect("textarea_end_is_line_end",
        area["cursor"] == 9);
    set(area, "cursor", 4);
    key_shift(astate, anodes, "Right");
    key_shift(astate, anodes, "Right");
    r = key_ctrl(astate, anodes, "c");
    f = f + expect("textarea_copy_selection_only",
        r["action"] == "copy" and
        astate["clipboard"] == "de");
    set(astate, "clipboard", "XY");
    r = key_ctrl(astate, anodes, "v");
    f = f + expect("textarea_paste_replaces_selection",
        area["text"] == "abc\nXYfgh\nij" and
        area["cursor"] == 6);
    r = key_ctrl(astate, anodes, "v");
    f = f + expect("textarea_paste_inserts_at_cursor",
        area["text"] == "abc\nXYXYfgh\nij");
    key_ctrl(astate, anodes, "a");
    f = f + expect("textarea_ctrl_a_selects_all",
        area["sel_anchor"] == 0 and
        area["cursor"] == len(area["text"]));
    key(astate, anodes, "Left");
    f = f + expect("textarea_left_collapses_selection",
        area["cursor"] == 0 and area["sel_anchor"] == -1);
    mouse(astate, anodes, 20, 515, 1, true);
    mouse(astate, anodes, 45, 515, 0, false);
    var span: list = dk_sel_span(area);
    f = f + expect("textarea_drag_selects",
        span[1] > span[0] and astate["drag_id"] == "area");
    r = mouse(astate, anodes, 45, 515, 1, false);
    f = f + expect("textarea_drag_release_is_not_drop",
        r["action"] == "" and astate["drag_id"] == "");
    frame = dk_render(anodes, dk_theme("dark"), "area");
    var caret: bool = false;
    var ci: int = 0;
    while (ci < len(frame["value"])) {
        if (frame["value"][ci][0] == "rect" and
            frame["value"][ci][3] == 2) { caret = true; }
        ci = ci + 1;
    }
    f = f + expect("textarea_caret_renders_when_focused",
        frame["ok"] and caret);
    # Slider drag through ui delegation.
    var slider: map = ui_slider("vol", 0, 640, 200, 36, "Vol",
                                10, 0, 20, 1)["value"];
    var snodes: list = list(slider);
    var sstate: map = dk_state_new();
    mouse(sstate, snodes, 50, 658, 1, true);
    mouse(sstate, snodes, 150, 658, 0, false);
    f = f + expect("slider_drag_moves_value",
        slider["value"] >= 14);
    mouse(sstate, snodes, 150, 658, 1, false);
    f = f + expect("slider_drag_release_clears",
        sstate["ui_dragging"] == "");
    # Focus ring is sized to the toolbar item, not the bar.
    var tools: map = dk_toolbar("tools", 0, 700, 300,
                                list("New", "Open", "Save"));
    frame = dk_render(list(tools), dk_theme("dark"), "tools");
    var ring_w: int = 0;
    ci = 0;
    while (ci < len(frame["value"])) {
        if (frame["value"][ci][0] == "rbox") {
            ring_w = frame["value"][ci][3];
        }
        ci = ci + 1;
    }
    f = f + expect("toolbar_focus_ring_is_item_sized",
        ring_w > 0 and ring_w < 100);
    # Dialog body wraps instead of truncating lines.
    var dlg: map = dk_dialog("dlg", 0, 0, 320, 240, "About",
        "one two three four five six seven eight nine ten " +
        "eleven twelve thirteen fourteen fifteen",
        list("Close"));
    frame = dk_render(list(dlg), dk_theme("dark"), "dlg");
    var ptexts: int = 0;
    ci = 0;
    while (ci < len(frame["value"])) {
        if (frame["value"][ci][0] == "ptext") {
            ptexts = ptexts + 1;
        }
        ci = ci + 1;
    }
    f = f + expect("dialog_body_wraps",
        frame["ok"] and ptexts >= 5);
    return f;
}

fn main() -> int {
    var failures: int = 0;
    failures = failures + scenario_theme_render();
    failures = failures + scenario_constructors();
    failures = failures + scenario_focus();
    failures = failures + scenario_menu_toolbar();
    failures = failures + scenario_dialog();
    failures = failures + scenario_split_tree_table();
    failures = failures + scenario_clipboard();
    failures = failures + scenario_dragdrop();
    failures = failures + scenario_a11y();
    failures = failures + scenario_dpi();
    failures = failures + scenario_ui_mix_and_invalid();
    failures = failures + scenario_layout_a11y();
    failures = failures + scenario_desktop_ux();
    print("SCENARIOS failures", failures);
    return failures;
}
'''

REQUIRED_PREFIXES = (
    "menu_", "dialog_", "focus_", "clipboard_", "dragdrop_",
    "a11y_", "dpi_", "theme_invalid",
)


def wait_for_desktop() -> None:
    wait = float(os.environ.get("NOD3_DESKTOP_WAIT", "120"))
    deadline = time.monotonic() + wait
    last_size = -1
    while True:
        if DESKTOP.exists():
            size = DESKTOP.stat().st_size
            if size == last_size and size > 0:
                return
            last_size = size
        if time.monotonic() >= deadline:
            raise AssertionError(
                f"std/desktop.n3 not available/stable after {wait}s")
        time.sleep(0.5)


def main() -> int:
    wait_for_desktop()
    env = dict(os.environ, NOD3_HOME=str(ROOT))
    with tempfile.TemporaryDirectory() as tmp:
        prog = pathlib.Path(tmp) / "desktop_scenarios.n3"
        prog.write_text(PROGRAM)
        proc = subprocess.run(
            [sys.executable, str(ROOT / "tools" / "nod3.py"),
             "run", str(prog)],
            cwd=ROOT, env=env, text=True, capture_output=True,
            timeout=300)
    passes = [line for line in proc.stdout.splitlines()
              if line.startswith("PASS ")]
    fails = [line for line in proc.stdout.splitlines()
             if line.startswith("FAIL ")]
    for line in passes:
        print(line)
    for line in fails:
        print(line)
    if proc.stderr.strip():
        for line in proc.stderr.splitlines():
            print(f"compiler: {line}")
    names = [line[5:] for line in passes]
    missing = [p for p in REQUIRED_PREFIXES
               if not any(n.startswith(p) for n in names)]
    assert proc.returncode == 0, (
        f"nod3 exit {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    assert not fails, f"scenario failures: {fails}"
    assert not missing, f"missing scenario groups: {missing}"
    assert len(passes) >= 60, f"only {len(passes)} PASS lines"
    print(f"desktop_scenarios: {len(passes)} PASS, 0 FAIL")
    return 0


if __name__ == "__main__":
    sys.exit(main())
