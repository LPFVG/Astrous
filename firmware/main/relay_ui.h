#pragma once
namespace relay_ui {
void init(void (*toggle)(bool),void (*answer)(int,bool));
void open();
void close();
bool enabled();
const char *status();
void update(bool on,const char *state,const char *description,bool online=false);
void pairing(int code);
}
