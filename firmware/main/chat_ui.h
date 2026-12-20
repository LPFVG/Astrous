#pragma once
#include <stdint.h>
#include <stddef.h>

struct cJSON;
namespace chat_ui {
bool relaying();
bool send_anima(const char *json);
void route_phone(bool enabled);
void direct_socket(bool enable);
void relay_online(bool online);
void receive_relay(cJSON *frame);
void init();
void start_ui_timer();
void ask(const char *text);
void ask_audio(const int16_t *pcm, size_t samples,bool follow=false);
void mouse_move(int dx, int dy);
void mouse_click(int button);
void set_listening(bool on);
void set_voice_status(const char *text);
void send_raw_json(const char *json);
void start_audio_stream(bool follow=false);
bool present_story(const char *text,int face);
void send_audio_chunk(const int16_t *pcm, size_t samples);
void end_audio_stream();
bool ws_connected();
bool is_busy();
}
