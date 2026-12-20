#pragma once
#include <cstdint>
struct cJSON;
namespace anima_ui {
void sample_motion(float ax,float ay,float az,float spin);
void sample_audio(int first,int second,const int16_t *pcm,int frames);
void enable(bool on,bool v2=false);
void sync_mode(cJSON *frame);
void tick();
void reflex_tick(bool visible);
void receive(cJSON *frame);
void story(cJSON *frame);
void transcript(const char *text);
bool dismiss();
void contact(bool stroke);
}
