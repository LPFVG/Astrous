#include "lvgl.h"
#include "settings_ui.h"
#include <cstdio>
#include <cstring>
namespace wifi_ui { bool is_enabled(){return true;} bool connected(){return true;} void set_enabled(bool){} void open(){} }
namespace assistant { bool run_inline(const char*) { return false; } }
namespace haptic {void click() {} void notice() {}}
namespace eyeui { void set_paused(bool){} }
static uint32_t fb[410*502]; static uint8_t drawbuf[410*502*4];
static void flush_cb(lv_display_t *d,const lv_area_t *a,uint8_t *px){int w=lv_area_get_width(a),h=lv_area_get_height(a);for(int y=0;y<h;y++)for(int x=0;x<w;x++){uint32_t v;memcpy(&v,px+(y*w+x)*4,4);int sx=a->x1+x,sy=a->y1+y;if(sx>=0&&sy>=0&&sx<410&&sy<502)fb[sy*410+sx]=v;}lv_display_flush_ready(d);}
int main(){lv_init();lv_display_t*d=lv_display_create(410,502);lv_display_set_color_format(d,LV_COLOR_FORMAT_ARGB8888);lv_display_set_flush_cb(d,flush_cb);lv_display_set_buffers(d,drawbuf,nullptr,sizeof(drawbuf),LV_DISPLAY_RENDER_MODE_PARTIAL);memset(fb,0,sizeof(fb));settings_ui::open();lv_timer_handler();lv_refr_now(nullptr);FILE*f=fopen("settings.ppm","wb");fprintf(f,"P6\n410 502\n255\n");for(int y=0;y<502;y++)for(int x=0;x<410;x++){uint32_t v=fb[y*410+x];fputc((v>>16)&255,f);fputc((v>>8)&255,f);fputc(v&255,f);}fclose(f);return 0;}
