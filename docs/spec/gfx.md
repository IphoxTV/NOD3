# L1 graphics/ui/audio (append after L0; full: LLM_SPEC.md; caps: agent.md)
try_gfx_open(w,h,title,mode) try_gfx_draw(h,list) try_gfx_present(h) try_gfx_save(h,p,fmt)
try_gfx_close(h) try_gfx_clipboard(h,op,text) // mode headless|window|auto batch validated whole; backend win32|cocoa|x11|headless + native_handle/native_aux
// draw: clear rect rrect(x,y,w,h,radius,r,g,b) box line circle pixel text(3x5) ptext(x,y,size9..28,r,g,b,"UTF-8") proportional AA
// events: key/mouse/wheel{delta>0=down} + shift/ctrl/alt/meta bools, close; clipboard get|set OS, headless=clipboard_unavailable
graphics: gfx_open gfx_draw gfx_present gfx_close gfx_run gfx_text_width gfx_clipboard_get gfx_clipboard_set
ui: ui_node ui_color ui_label ui_layout_row ui_layout_col ui_layout_grid ui_render ui_render_focus
 ui_hit ui_input_new ui_input_event // UI-as-data+input
audio: audio_tone audio_mix audio_wav audio_save_wav // PCM16/WAV synth
gfx3d: g3_render/g3_render_ex (6-plane clip, texture) g3_texture/g3_texture_ex g3_sample_texture // software 3D
