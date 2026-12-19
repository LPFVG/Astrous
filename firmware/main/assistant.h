#pragma once
#include <string>

namespace assistant {
void init();
void tick();
std::string augment(const std::string &text);
void process_reply(std::string &reply);
bool try_run_local(const char *text);
bool run_inline(const char *line);

int script_count();
int script_id(int slot);
const char *script_name(int slot);
const char *script_body(int slot);
bool script_running(int slot);
bool script_paused(int slot);
bool script_armed(int slot);
bool run_script(int slot);
bool stop_script(int slot);
bool run_by_id(int id);
bool run_by_name(const char *name);
bool stop_by_name(const char *name);
bool remove_by_slot(int slot);
bool remove_by_name(const char *name);
bool trigger_event(const char *event);
void finish_script(int slot);
void save_remote_script(int id, const char *name, const char *body);
using HwCallback = void (*)(const char *line);
void set_hw_callback(HwCallback cb);
}  
