# L1 graphics/ui/audio (append after L0; full: LLM_SPEC.md; caps: agent.md)
try_gfx_open(w,h,title,mode) try_gfx_draw(h,list) try_gfx_present(h) try_gfx_save(h,p,fmt)
try_gfx_close(h) // mode headless|window|auto batch validated whole
graphics: gfx_open gfx_draw gfx_present gfx_close gfx_run
ui: ui_node ui_color ui_label ui_layout_row ui_layout_col ui_layout_grid ui_render ui_render_focus
 ui_hit ui_input_new ui_input_event // UI-as-data+input
audio: audio_tone audio_mix audio_wav audio_save_wav // PCM16/WAV synth
