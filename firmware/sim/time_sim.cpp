#include "lvgl.h"
#include "time_tools.h"
#include "eye_ui.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
namespace assistant {
int script_count(){return 2;} int script_id(int i){return i+1;} const char*script_name(int i){return i==0?"夜间勿扰":i==1?"喝水提醒":"";} const char*script_body(int){return "";} bool script_running(int i){return i==0;} bool script_paused(int){return false;} bool script_armed(int i){return i==1;} bool run_script(int){return true;} bool stop_script(int){return true;} bool remove_by_slot(int){return true;}
}
namespace eyeui { void set_paused(bool){} void set_expr(Expr){} void set_state(State){} void blink_now(){} }
namespace haptic { void alarm(int){} void stop(){} }
static uint32_t fb[410*502]; static uint8_t drawbuf[410*502*4];
static void flush_cb(lv_display_t*d,const lv_area_t*a,uint8_t*px){int w=lv_area_get_width(a),h=lv_area_get_height(a);for(int y=0;y<h;y++)for(int x=0;x<w;x++){uint32_t v;memcpy(&v,px+(y*w+x)*4,4);int sx=a->x1+x,sy=a->y1+y;if(sx>=0&&sy>=0&&sx<410&&sy<502)fb[sy*410+sx]=v;}lv_display_flush_ready(d);}
int main(){lv_init();lv_display_t*d=lv_display_create(410,502);lv_display_set_color_format(d,LV_COLOR_FORMAT_ARGB8888);lv_display_set_flush_cb(d,flush_cb);lv_display_set_buffers(d,drawbuf,nullptr,sizeof(drawbuf),LV_DISPLAY_RENDER_MODE_PARTIAL);memset(fb,0,sizeof(fb));time_tools::init(nullptr);time_tools::open();lv_obj_t*p=lv_obj_get_child(lv_layer_top(),0);if(p)lv_obj_set_y(p,0); int tab=getenv("TAB")?atoi(getenv("TAB")):0; if(tab>0) time_tools::select_mode(tab); lv_refr_now(nullptr);FILE*f=fopen("time.ppm","wb");fprintf(f,"P6\n410 502\n255\n");for(int y=0;y<502;y++)for(int x=0;x<410;x++){uint32_t v=fb[y*410+x];fputc((v>>16)&255,f);fputc((v>>8)&255,f);fputc(v&255,f);}fclose(f);return 0;}
