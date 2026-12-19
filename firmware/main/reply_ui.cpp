#include "reply_ui.h"
#include "eye_ui.h"
#include "dial_hands.h"
#include <src/misc/lv_text_private.h>
#include <algorithm>
#include <string_view>

extern "C" const lv_font_t cjk24;
namespace reply_ui {
namespace {
using namespace eyeui;
using std::size_t;
constexpr int pitch=30;
constexpr uint32_t ink=0x1F2A44, paper=0xF2EBDD;
constexpr std::u32string_view closing=U"，。！？、：；）】》」』’”…,.!?:;)]%";
constexpr std::u32string_view opening=U"（【《「『‘“([";
bool word(uint32_t c) {
    return (c>='0' && c<='9') || (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_';
}

Layout script;
auto &lines=script.lines;
bool complete=false,live=false;
size_t cue=0;
void expressThrough(uint32_t offset) {
    while (cue<script.cues.size() && script.cues[cue].offset<=offset)
        set_reply_expression(script.cues[cue++].expression);
}
lv_obj_t *card=nullptr,*labels[rows]={};
size_t page=0;
int row=0, count=0;
uint32_t pos=0, started=0, typed=0, hold=0;
enum Stage { Enter, Typing, Read, Leave };
Stage stage=Enter;

void show_page(uint32_t now) {
    count=live ? rows : std::min(rows,int(lines.size()-page));
    const int height=48+pitch*(count-1);
    lv_obj_set_size(card,368,height);
    lv_obj_set_pos(card,21,426-height/2);
    for (int i=0;i<rows;i++) {
        lv_obj_set_flag(labels[i],LV_OBJ_FLAG_HIDDEN,i>=count);
        if (i>=count) continue;
        lv_label_set_text(labels[i],"");
        if (page+i>=lines.size()) continue;
        const Line &line=lines[page+i];
        
        lv_obj_set_pos(labels[i],count==1 ? (368-line.pixels)/2 : 16,1+i*pitch);
    }
    stage=Enter;
    started=now;
    pos=row=0;
    expressThrough(lines[page].offset);
    lv_obj_set_style_bg_opa(card,page ? 255 : 0,0);
    lv_obj_set_style_translate_y(card,page ? 0 : 6,0);
}
} 

Layout layout(const std::string &raw,bool final,bool streaming) {
    Layout result;
    std::string text;
    text.reserve(raw.size());
    
    
    for (size_t i=0;i<raw.size();) {
        if (raw[i]=='[') {
            size_t end=i+1;
            while (end<raw.size() && end-i<=16 && raw[end]>='a' && raw[end]<='z') ++end;
            if (!final && end==raw.size() && end-i<=16) break;
            if (end<raw.size() && raw[end]==']' && end-i<=16) {
                auto e=expression_named(raw.substr(i+1,end-i-1).c_str());
                if (e!=EX_COUNT) {
                    result.cues.push_back({uint32_t(text.size()),e});
                    i=end+1;
                    continue;
                }
            }
        }
        text+=raw[i++];
    }
    result.length=text.size();
    const char *src=text.c_str();
    uint32_t cur=0;
    while (cur<text.size()) {
        if (src[cur]==' ' || src[cur]=='\r' || src[cur]=='\n' || src[cur]=='\t') { ++cur; continue; }
        uint32_t begin=cur,cut=cur,prev=0;
        int pixels=0,cutWidth=0;
        uint32_t clause=0;
        int clauseWidth=0;
        while (cur<text.size() && src[cur]!='\n' && src[cur]!='\r') {
            uint32_t next=cur;
            uint32_t c=lv_text_encoded_next(src,&next);
            if (next<=cur) { ++cur; continue; }
            int advance=lv_font_get_glyph_width(&cjk24,c,0);
            if (closing.find(c)==closing.npos && opening.find(prev)==opening.npos &&
                !(word(prev) && word(c))) {
                cut=cur;
                cutWidth=pixels;
                if (pixels>=width*2/3 && closing.find(prev)!=closing.npos) {
                    clause=cur;
                    clauseWidth=pixels;
                }
            }
            if (pixels+advance>width && cur>begin) {
                
                
                if (streaming) break;
                if (clause>begin) { cur=clause; pixels=clauseWidth; }
                else if (cut>begin) { cur=cut; pixels=cutWidth; }
                break;
            }
            pixels+=advance;
            cur=next;
            prev=c;
        }
        auto line=text.substr(begin,cur-begin);
        while (!line.empty() && (line.back()==' ' || line.back()=='\t')) {
            pixels-=lv_font_get_glyph_width(&cjk24,line.back(),0);
            line.pop_back();
        }
        if (!line.empty()) result.lines.push_back({std::move(line),pixels,begin});
    }
    if (final && result.lines.empty())
        result.lines.push_back({"...",3*lv_font_get_glyph_width(&cjk24,'.',0),0});
    return result;
}

void start(lv_obj_t *parent,const std::string &text,uint32_t now) {
    clear();
    receive(parent,text,true,now);
}

void receive(lv_obj_t *parent,const std::string &text,bool final,uint32_t now) {
    live|=!final;
    complete=final;
    script=layout(text,final,live);
    if (card) return;
    if (lines.empty()) { expressThrough(script.length); return; }
    if (script.cues.empty() || script.cues.front().offset>lines.front().offset)
        set_reply_expression(EX_NEUTRAL);
    card=lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_clear_flag(card,LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(card,LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(card,lv_color_hex(ink),0);
    lv_obj_set_style_radius(card,24,0);
    for (int i=0;i<rows;i++) {
        auto *label=labels[i]=lv_label_create(card);
        lv_obj_remove_style_all(label);
        lv_obj_set_style_text_font(label,&cjk24,0);
        lv_obj_set_style_text_color(label,lv_color_hex(paper),0);
        lv_obj_set_size(label,width,cjk24.line_height);
        lv_obj_set_pos(label,16,1+pitch*i);
        lv_label_set_long_mode(label,LV_LABEL_LONG_CLIP);
        lv_obj_clear_flag(label,LV_OBJ_FLAG_CLICKABLE);
    }
    page=0;
    show_page(now);
}

bool update(uint32_t now) {
    if (!card) return !complete;
    uint32_t elapsed=now-started;
    if (stage==Enter) {
        uint32_t t=std::min<uint32_t>(140,elapsed);
        if (!page) {
            watchface::hands::reading(t/140.f);
            lv_obj_set_style_bg_opa(card,255*t/140,0);
            lv_obj_set_style_translate_y(card,6-6*t/140,0);
        }
        if (t<140) return true;
        stage=Typing;
        typed=now-40;
    }
    if (stage==Typing && now-typed>=40) {
        if (page+row>=lines.size()) return true;
        auto &line=lines[page+row];
        if (pos<line.text.size()) {
            expressThrough(line.offset+pos);
            lv_text_encoded_next(line.text.c_str(),&pos);
            lv_label_set_text(labels[row],line.text.substr(0,pos).c_str());
            typing_pulse();
            typed=now;
        }
        if (pos==line.text.size()) {
            const bool last=page+row+1==lines.size();
            if (last) expressThrough(script.length);
            if (last && !complete) return true;
            pos=0;
            if (++row==count || last) {
                hold=1200;
                for (int i=0;i<row;i++) hold+=4*lines[page+i].pixels;
                
                hold=std::min<uint32_t>(hold,2840);
                stage=Read;
                started=typed;
            }
        }
    } else if (stage==Read && elapsed>=hold) {
        stage=Leave;
        started+=hold;
    }
    if (stage==Leave) {
        uint32_t t=std::min<uint32_t>(160,now-started);
        if (page+count>=lines.size()) {
            watchface::hands::reading(1-t/160.f);
            lv_obj_set_style_bg_opa(card,255-255*t/160,0);
        }
        for (auto *label:labels) lv_obj_set_style_text_opa(label,255-255*t/160,0);
        if (t>=160) {
            page+=count;
            if (page>=lines.size()) { clear(); return false; }
            for (auto *label:labels) lv_obj_set_style_text_opa(label,255,0);
            show_page(now);
        }
    }
    return true;
}

void clear() {
    watchface::hands::reading(0);
    if (card) lv_obj_delete(card);
    card=nullptr;
    script=Layout{};
    complete=live=false;
    cue=0;
    set_reply_expression(EX_COUNT);
}
} 
