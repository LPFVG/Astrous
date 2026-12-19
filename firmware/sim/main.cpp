#include <cstdlib>
#include "lvgl.h"
#include "v52_face.h"
#include <cstdio>
#include <cstring>
static uint32_t fb[410*502];
static uint8_t drawbuf[410*502*4];
static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
  int w = lv_area_get_width(a), h = lv_area_get_height(a);
  for (int y=0;y<h;y++) for(int x=0;x<w;x++) {
    int sx=a->x1+x, sy=a->y1+y;
    if(sx<0||sy<0||sx>=410||sy>=502) continue;
    uint32_t v; memcpy(&v, px + (y*w+x)*4, 4);
    fb[sy*410+sx] = v;
  }
}
int main(){
  lv_init();
  lv_display_t *d = lv_display_create(410,502);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_ARGB8888);
  lv_display_set_flush_cb(d, flush_cb);
  lv_display_set_buffers(d, drawbuf, nullptr, sizeof(drawbuf), LV_DISPLAY_RENDER_MODE_PARTIAL);
  memset(fb,0,sizeof(fb));
  v52_face::init();
  v52_face::set_time("10:09"); v52_face::set_battery(86); v52_face::set_second(15); v52_face::set_subtitle(getenv("SUB") ? getenv("SUB") : "你好世界"); v52_face::set_status("SPEAKING...");
  v52_face::tick(600); if(getenv("AOD")) v52_face::set_aod(true);
  lv_timer_handler();
  lv_refr_now(nullptr);
  FILE *f=fopen("sim.ppm","wb");
  fprintf(f,"P6\n410 502\n255\n");
  for(int y=0;y<502;y++) for(int x=0;x<410;x++){
    uint32_t v=fb[y*410+x]; unsigned char r=(v>>16)&255,g=(v>>8)&255,b=v&255;
    fputc(r,f);fputc(g,f);fputc(b,f);
  }
  fclose(f);
  return 0;
}
