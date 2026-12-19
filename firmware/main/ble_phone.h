#pragma once
#include <cstdint>
namespace ble_phone {
bool init();
bool stop();
bool connected();
enum class Link { Starting, Advertising, Subscribing, Ready, Failed };
Link link();
const char *failure();
int pairing_code();
void confirm(int code,bool accept);
uint32_t generation();
bool send_text(const char *json);
void pump();
bool poll(char *out, int maxlen);
}
