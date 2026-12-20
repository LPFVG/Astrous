#pragma once

namespace voice_ui {
using TextCallback = void (*)(const char *text);
void init();
void stop();
bool is_running();
bool listen_once();
void set_text_callback(TextCallback cb);
}
