#pragma once
#include <cstring>
#include <vector>
#include "lvgl.h"
#include "eye_ui.h"

extern "C" const lv_font_t cjk24, ui_18, ui_30;

namespace ui {
constexpr uint32_t CREAM = 0xF8F2E6, PAPER = 0xFFFCF5, NAVY = 0x1F2A44;
constexpr uint32_t MUTED = 0x6D7078, LINE = 0xDFD7C7, SAND = 0xECE4D5;
constexpr uint32_t RED = 0xC64036, GREEN = 0x267461, AMBER = 0x996126;

inline lv_font_t compact(lv_font_t f, int height, int baseline) {
    f.line_height = height;
    f.base_line = baseline;
    if (f.dsc != cjk24.dsc) f.fallback = &cjk24;
    return f;
}
inline const lv_font_t *body() { static const auto f = compact(cjk24, 32, 7); return &f; }
inline const lv_font_t *small() { static const auto f = compact(ui_18, 25, 6); return &f; }
inline const lv_font_t *title() { static const auto f = compact(ui_30, 38, 8); return &f; }

inline void base(lv_obj_t *o) {
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}
inline void rect(lv_obj_t *o, int x, int y, int w, int h) {
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
}
inline void fill(lv_obj_t *o, uint32_t c) {
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
}
inline lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, uint32_t c, int radius=0) {
    auto o = lv_obj_create(p);
    base(o);
    rect(o,x,y,w,h);
    fill(o,c);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_clear_flag(o,LV_OBJ_FLAG_CLICKABLE);
    return o;
}
inline void ink(lv_obj_t *o, uint32_t c) { lv_obj_set_style_text_color(o,lv_color_hex(c),0); }
inline lv_obj_t *label(lv_obj_t *p, const char *s, const lv_font_t *f, uint32_t c, int x, int y) {
    auto l = lv_label_create(p);
    base(l);
    lv_obj_set_style_text_font(l,f,0);
    ink(l,c);
    lv_obj_set_pos(l,x,y);
    lv_label_set_text(l,s);
    return l;
}
inline void text(lv_obj_t *l, const char *s) {
    if (strcmp(lv_label_get_text(l),s)) lv_label_set_text(l,s);
}
inline lv_obj_t *line(lv_obj_t *p, const char *s, int x, int y, int w, const lv_font_t *f=body(),
                      uint32_t c=NAVY, lv_text_align_t align=LV_TEXT_ALIGN_CENTER) {
    auto l = label(p,s,f,c,x,y);
    lv_obj_set_width(l,w);
    lv_obj_set_style_text_align(l,align,0);
    lv_label_set_long_mode(l,LV_LABEL_LONG_DOT);
    lv_obj_set_height(l,f->line_height);
    return l;
}
inline void shift(void *v, int32_t n) { lv_obj_set_style_translate_y((lv_obj_t*)v,n,0); }
inline void motion(lv_obj_t *o, int from, int to, lv_anim_exec_xcb_t fn=shift, int ms=170) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a,o);
    lv_anim_set_values(&a,from,to);
    lv_anim_set_duration(&a,ms);
    lv_anim_set_path_cb(&a,lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a,fn);
    lv_anim_start(&a);
}
inline void tint(lv_obj_t *o, uint32_t bg) {
    fill(o,bg);
    lv_obj_set_style_bg_color(o,lv_color_mix(lv_color_hex(NAVY),lv_color_hex(bg),45),LV_STATE_PRESSED);
    if (bg==NAVY) lv_obj_set_style_bg_color(o,lv_color_hex(0x43506A),LV_STATE_PRESSED);
}
inline lv_obj_t *button(lv_obj_t *p, int x, int y, int w, int h, const char *s,
                        lv_event_cb_t cb, uint32_t bg=NAVY, uint32_t fg=CREAM,
                        const lv_font_t *f=body(), intptr_t data=0) {
    auto b = lv_button_create(p);
    base(b);
    rect(b,x,y,w,h);
    tint(b,bg);
    lv_obj_set_style_radius(b,h/2,0);
    auto l = line(b,s,0,0,w-6,f,fg);
    lv_obj_center(l);
    if (cb) lv_obj_add_event_cb(b,cb,LV_EVENT_CLICKED,(void*)data);
    return b;
}
inline void column(lv_obj_t *o, int gap, int pad=0) {
    lv_obj_add_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(o,LV_DIR_VER);
    lv_obj_set_scrollbar_mode(o,LV_SCROLLBAR_MODE_AUTO);
    lv_obj_set_style_bg_color(o,lv_color_hex(MUTED),LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(o,LV_OPA_50,LV_PART_SCROLLBAR);
    lv_obj_set_style_width(o,3,LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_all(o,pad,0);
    lv_obj_set_style_pad_row(o,gap,0);
    lv_obj_set_flex_flow(o,LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(o,LV_FLEX_ALIGN_START,LV_FLEX_ALIGN_CENTER,LV_FLEX_ALIGN_CENTER);
}



struct Page { lv_obj_t *root; void (*back)(); };
inline std::vector<Page> pages;
inline bool covered() { return !pages.empty(); }
inline bool front(lv_obj_t *p) { return covered() && pages.back().root == p; }
inline void back() { if (covered()) pages.back().back(); }
inline void go_back(lv_event_t *) { back(); }
inline lv_obj_t *page(void (*on_back)(),bool pauseDial=true) {
    if (covered()) lv_obj_add_flag(pages.back().root,LV_OBJ_FLAG_HIDDEN);
    else if (pauseDial) eyeui::set_paused(true);
    auto p = box(lv_layer_top(),0,0,410,502,CREAM);
    lv_obj_add_flag(p,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(p,LV_OBJ_FLAG_GESTURE_BUBBLE);
    pages.push_back({p,on_back});
    lv_obj_add_event_cb(p,[](lv_event_t *e) {
        auto root = lv_event_get_target(e);
        for (auto it=pages.begin(); it!=pages.end(); ++it) {
            if (it->root!=root) continue;
            pages.erase(it);
            if (covered()) lv_obj_clear_flag(pages.back().root,LV_OBJ_FLAG_HIDDEN);
            else eyeui::set_paused(false);
            break;
        }
    },LV_EVENT_DELETE,nullptr);
    return p;
}
inline lv_obj_t *header(lv_obj_t *p, const char *name) {
    button(p,39,22,56,56,LV_SYMBOL_LEFT,go_back,SAND,NAVY,&lv_font_montserrat_20);
    auto t = line(p,name,98,31,214,title());
    motion(t,7,0);
    return t;
}
inline void emblem(lv_obj_t *p, const char *symbol, uint32_t color=NAVY) {
    for (int d : {150,126}) {
        auto ring=box(p,0,0,d,d,CREAM,d/2);
        lv_obj_align(ring,LV_ALIGN_TOP_MID,0,150-d/2);
        lv_obj_set_style_border_width(ring,1,0);
        lv_obj_set_style_border_color(ring,lv_color_hex(LINE),0);
    }
    auto core=box(p,0,0,100,100,color,50);
    lv_obj_align(core,LV_ALIGN_TOP_MID,0,100);
    lv_obj_center(label(core,symbol,&lv_font_montserrat_40,CREAM,0,0));
    motion(core,8,0);
}
} 
