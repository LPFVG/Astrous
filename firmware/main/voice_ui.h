#pragma once

namespace voice_ui {
using TextCallback = void (*)(const char *text);
void init();
void stop();
bool is_running();
void set_text_callback(TextCallback cb);
}
