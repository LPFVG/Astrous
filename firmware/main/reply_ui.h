#pragma once
#include "eye_motion.h"
#include <lvgl.h>
#include <string>
#include <vector>

namespace reply_ui {
constexpr int width=336, rows=3;
struct Line {
    std::string text;
    int pixels;
    uint32_t offset;   
};
struct Cue {
    uint32_t offset;
    eyeui::Expr expression;
};
struct Layout {
    std::vector<Line> lines;
    std::vector<Cue> cues;
    uint32_t length=0;
};
Layout layout(const std::string &text,bool final=true,bool streaming=false);

void receive(lv_obj_t *parent,const std::string &snapshot,bool final,uint32_t now);
void start(lv_obj_t *parent,const std::string &text,uint32_t now);
bool update(uint32_t now);
void clear();
}
