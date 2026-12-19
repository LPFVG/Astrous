#include "script_ui.h"

#include <cstdio>
#include <cstring>
#include <string>


#include "lvgl.h"
#include "assistant.h"
#include "ui_style.h"
#include "eye_ui.h"
namespace {
lv_obj_t *s_layer = nullptr;
int s_slot = -1;

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
    size_t i = 0; while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}
std::string quoted(const std::string &line, size_t start, std::string &rest) {
    size_t a = line.find('"', start); if (a == std::string::npos) return "";
    size_t b = line.find('"', a + 1); if (b == std::string::npos) return "";
    rest = trim(line.substr(b + 1));
    return line.substr(a + 1, b - a - 1);
}
}  

namespace script_ui {
bool is_open() { return s_layer != nullptr; }
void close() {
    if (!s_layer) return;
    lv_obj_delete(s_layer); s_layer = nullptr;
    if (s_slot >= 0) assistant::finish_script(s_slot);
    s_slot = -1;

}
void show(int slot) {
    if (s_layer) close();
    s_slot = slot;
    using namespace ui;
    s_layer=page(close);
    auto heading=header(s_layer,"脚本");
    auto content=box(s_layer,30,95,350,363,PAPER,30);
    column(content,18,22);
    const char *body = assistant::script_body(slot);
    if (body) {
        for (size_t pos = 0; pos < strlen(body);) {
            const char *nlp = strchr(body + pos, '\n');
            size_t nl = nlp ? (size_t)(nlp - body) : strlen(body);
            std::string line = trim(std::string(body + pos, nl - pos));
            pos = nl + 1;
            if (line.rfind("ui begin", 0) == 0) {
                std::string rest; std::string title = quoted(line, 8, rest);
                if (!title.empty()) ui::text(heading,title.c_str());
            } else if (line.rfind("ui label", 0) == 0) {
                std::string rest;
                auto caption=quoted(line,8,rest);
                auto l=label(content,caption.c_str(),ui::body(),NAVY,0,0);
                lv_obj_set_width(l,306);
                lv_obj_set_style_text_line_space(l,4,0);
                lv_label_set_long_mode(l,LV_LABEL_LONG_WRAP);
            } else if (line.rfind("ui button", 0) == 0) {
                std::string action;
                auto caption=quoted(line,9,action);
                if (action.size()>=2 && action.front()=='"' && action.back()=='"')
                    action=action.substr(1,action.size()-2);
                auto b=button(content,0,0,306,62,caption.c_str(),nullptr,
                              action=="close" ? SAND : NAVY,action=="close" ? NAVY : CREAM);
                lv_obj_add_event_cb(b,[](lv_event_t *e) {
                    auto action=static_cast<std::string*>(lv_event_get_user_data(e));
                    if (lv_event_get_code(e)==LV_EVENT_DELETE) delete action;
                    else if (lv_event_get_code(e)==LV_EVENT_CLICKED) {
                        std::string cmd=*action; 
                        if (cmd=="close") close();
                        else assistant::run_inline(cmd.c_str());
                    }
                },LV_EVENT_ALL,new std::string(action));
            } else if (line == "ui end") {
                break;
            }
        }
    }

}
}  
