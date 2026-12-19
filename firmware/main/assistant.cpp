#include "assistant.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"

#include "eye_ui.h"
#include "haptic.h"
#include "script_ui.h"

namespace {
constexpr const char *TAG = "ASSIST";
constexpr int MAX_SCRIPTS = 12;

struct Script {
    int id = 0;
    std::string name;
    std::string body;
    std::vector<std::string> queue;
    uint32_t wait_ms = 0;
    uint32_t wait_until = 0;
    bool running = false;
    bool paused = false;
    bool background = false;
    bool loop = false;
    bool has_bind = false;
    bool has_ui = false;
    std::string bind_event;
};

std::string s_memory;
Script s_scripts[MAX_SCRIPTS];
assistant::HwCallback s_hw_cb = nullptr;

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0; while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}
std::string normalize(std::string s) {
    for (char &c : s) if (c == ' ' || c == '\t' || c == '-') c = '_';
    return s;
}
void save_memory() {
    nvs_handle_t h;
    if (nvs_open("assistant", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, "memory", s_memory.c_str());
    nvs_commit(h); nvs_close(h);
}
void save_script(int i) {
    nvs_handle_t h;
    if (nvs_open("assistant", NVS_READWRITE, &h) != ESP_OK) return;
    char kn[16], kb[16], ki[16];
    std::snprintf(kn, sizeof(kn), "sn%d", i);
    std::snprintf(kb, sizeof(kb), "sb%d", i);
    std::snprintf(ki, sizeof(ki), "si%d", i);
    nvs_set_str(h, kn, s_scripts[i].name.c_str());
    nvs_set_str(h, kb, s_scripts[i].body.c_str());
    nvs_set_i32(h, ki, s_scripts[i].id);
    nvs_commit(h); nvs_close(h);
}
void parse_script(int i) {
    Script &sc = s_scripts[i];
    sc.background = sc.loop = sc.has_bind = sc.has_ui = false;
    sc.bind_event.clear();
    for (size_t pos = 0; pos < sc.body.size();) {
        size_t nl = sc.body.find('\n', pos); if (nl == std::string::npos) nl = sc.body.size();
        std::string line = trim(sc.body.substr(pos, nl - pos));
        pos = nl + 1;
        if (line == "background") sc.background = true;
        else if (line == "loop") sc.loop = true;
        else if (line.rfind("bind ", 0) == 0) { sc.has_bind = true; sc.bind_event = normalize(trim(line.substr(5))); }
        else if (line.rfind("ui ", 0) == 0 || line == "ui") sc.has_ui = true;
    }
}
void set_memo(const std::string &key, const std::string &val) {
    if (key.empty()) return;
    std::string line = key + "=" + val;
    std::string out, cur; size_t pos = 0; bool replaced = false;
    while (pos <= s_memory.size()) {
        size_t nl = s_memory.find('\n', pos); if (nl == std::string::npos) nl = s_memory.size();
        cur = s_memory.substr(pos, nl - pos);
        if (cur.rfind(key + "=", 0) == 0) { out += line; replaced = true; }
        else if (!cur.empty()) out += cur;
        if (!out.empty() && out.back() != '\n' && nl < s_memory.size()) out += '\n';
        pos = nl + 1;
    }
    if (!replaced) { if (!out.empty() && out.back() != '\n') out += '\n'; out += line; }
    s_memory = out; save_memory();
}
int find_slot_by_id(int id) {
    for (int i = 0; i < MAX_SCRIPTS; ++i) if (s_scripts[i].id == id && !s_scripts[i].name.empty()) return i;
    return -1;
}
int find_slot_by_name(const std::string &name) {
    for (int i = 0; i < MAX_SCRIPTS; ++i) if (s_scripts[i].name == name) return i;
    return -1;
}
int next_id() {
    int mx = 0;
    for (int i = 0; i < MAX_SCRIPTS; ++i) if (s_scripts[i].id > mx) mx = s_scripts[i].id;
    return mx + 1;
}
bool store_script(int id, const std::string &name, const std::string &body) {
    if (name.empty() || body.empty()) return false;
    int slot = id > 0 ? find_slot_by_id(id) : -1;
    if (slot < 0) slot = find_slot_by_name(name);
    if (slot < 0) {
        for (int i = 0; i < MAX_SCRIPTS; ++i) if (s_scripts[i].name.empty()) { slot = i; break; }
    }
    if (slot < 0) { ESP_LOGW(TAG, "script slots full"); return false; }
    s_scripts[slot].id = id > 0 ? id : (s_scripts[slot].id > 0 ? s_scripts[slot].id : next_id());
    s_scripts[slot].name = name;
    s_scripts[slot].body = body;
    parse_script(slot);
    save_script(slot);
    ESP_LOGI(TAG, "stored script #%d %s", s_scripts[slot].id, name.c_str());
    return true;
}
void expr_from(const std::string &v) {
    const auto expr = eyeui::expression_named(v.c_str());
    eyeui::set_expr(expr == eyeui::EX_COUNT ? eyeui::EX_NEUTRAL : expr);
}
void fill_queue(Script &sc) {
    sc.queue.clear();
    for (size_t pos = 0; pos < sc.body.size();) {
        size_t nl = sc.body.find('\n', pos); if (nl == std::string::npos) nl = sc.body.size();
        std::string line = trim(sc.body.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty()) continue;
        if (line == "background" || line == "loop" || line.rfind("bind ", 0) == 0 ||
            line.rfind("ui ", 0) == 0 || line == "ui") continue;
        sc.queue.push_back(line);
    }
}
bool exec_line(const std::string &line) {
    ESP_LOGI(TAG, "cmd: %s", line.c_str());
    if ((line.rfind("wifi ", 0) == 0 || line.rfind("ble ", 0) == 0 ||
         line.rfind("voice ", 0) == 0 || line.rfind("screen ", 0) == 0 ||
         line.rfind("brightness ", 0) == 0 || line == "reboot") && s_hw_cb) {
        s_hw_cb(line.c_str());
        return true;
    }
    if (line.rfind("vibrate ", 0) == 0) { haptic::alarm(atoi(line.c_str() + 8)); return true; }
    if (line.rfind("delay ", 0) == 0) return true;  
    if (line.rfind("eye ", 0) == 0) { expr_from(trim(line.substr(4))); eyeui::set_state(eyeui::ST_ARMED); return true; }
    if (line.rfind("say ", 0) == 0) { eyeui::say(line.substr(4).c_str()); return true; }
    if (line == "aod") { eyeui::set_state(eyeui::ST_IDLE); return true; }
    if (line == "wake") { eyeui::set_state(eyeui::ST_ARMED); return true; }
    if (line.rfind("run ", 0) == 0) {
        const std::string t = trim(line.substr(4));
        int id = atoi(t.c_str());
        if (id > 0) assistant::run_by_id(id); else assistant::run_by_name(t.c_str());
        return true;
    }
    if (line.rfind("stop ", 0) == 0) {
        const std::string t = trim(line.substr(5));
        int id = atoi(t.c_str());
        if (id > 0) { int s = find_slot_by_id(id); if (s >= 0) assistant::stop_script(s); }
        else assistant::stop_by_name(t.c_str());
        return true;
    }
    return false;
}
void requeue(Script &sc) { fill_queue(sc); }

bool looks_like_id(const std::string &s, int &id) {
    if (s.empty()) return false;
    for (char c : s) if (!isdigit((unsigned char)c)) return false;
    id = atoi(s.c_str()); return id > 0;
}
std::string target_after(const char *text, const char *verb) {
    const char *p = strstr(text, verb); if (!p) return "";
    p += strlen(verb);
    while (*p == ' ' || *p == ':' || *p == '：') ++p;
    return trim(p);
}
}  

namespace assistant {

void init() {
    nvs_handle_t h;
    if (nvs_open("assistant", NVS_READONLY, &h) == ESP_OK) {
        size_t len = 0;
        if (nvs_get_str(h, "memory", nullptr, &len) == ESP_OK && len > 1) {
            std::vector<char> b(len); if (nvs_get_str(h, "memory", b.data(), &len) == ESP_OK) s_memory = b.data();
        }
        for (int i = 0; i < MAX_SCRIPTS; ++i) {
            char kn[16], kb[16], ki[16]; std::snprintf(kn, sizeof(kn), "sn%d", i); std::snprintf(kb, sizeof(kb), "sb%d", i); std::snprintf(ki, sizeof(ki), "si%d", i);
            size_t nl = 0, bl = 0;
            if (nvs_get_str(h, kn, nullptr, &nl) == ESP_OK && nl > 1) { std::vector<char> b(nl); if (nvs_get_str(h, kn, b.data(), &nl) == ESP_OK) s_scripts[i].name = b.data(); }
            if (nvs_get_str(h, kb, nullptr, &bl) == ESP_OK && bl > 1) { std::vector<char> b(bl); if (nvs_get_str(h, kb, b.data(), &bl) == ESP_OK) s_scripts[i].body = b.data(); }
            int32_t id = 0; if (nvs_get_i32(h, ki, &id) == ESP_OK) s_scripts[i].id = id;
            if (s_scripts[i].id <= 0 && !s_scripts[i].name.empty()) s_scripts[i].id = i + 1;
            parse_script(i);
        }
        nvs_close(h);
    }
    ESP_LOGI(TAG, "memory=%u scripts=%d", (unsigned)s_memory.size(), script_count());
    
    
    for (int i = 0; i < MAX_SCRIPTS; ++i) if (s_scripts[i].background && !s_scripts[i].name.empty()) run_script(i);
}

int script_count() { int n = 0; for (auto &s : s_scripts) if (!s.name.empty()) ++n; return n; }
int script_id(int slot) { return (slot >= 0 && slot < MAX_SCRIPTS) ? s_scripts[slot].id : 0; }
const char *script_name(int slot) { return (slot >= 0 && slot < MAX_SCRIPTS) ? s_scripts[slot].name.c_str() : ""; }
const char *script_body(int slot) { return (slot >= 0 && slot < MAX_SCRIPTS) ? s_scripts[slot].body.c_str() : ""; }
bool script_running(int slot) { return slot >= 0 && slot < MAX_SCRIPTS && s_scripts[slot].running; }
bool script_paused(int slot) { return slot >= 0 && slot < MAX_SCRIPTS && s_scripts[slot].paused; }
bool script_armed(int slot) { return slot >= 0 && slot < MAX_SCRIPTS && s_scripts[slot].has_bind && !s_scripts[slot].paused; }

bool run_script(int slot) {
    if (slot < 0 || slot >= MAX_SCRIPTS || s_scripts[slot].name.empty()) return false;
    Script &sc = s_scripts[slot];
    sc.paused = false;
    if (sc.has_ui) {
        sc.running = true;
        sc.wait_ms = 0;
        script_ui::show(slot);
        return true;
    }
    fill_queue(sc);
    if (sc.queue.empty()) return false;
    sc.running = true; sc.wait_ms = 0; sc.wait_until = 0;
    eyeui::set_state(eyeui::ST_ARMED);
    ESP_LOGI(TAG, "run script #%d %s (%u cmds)", sc.id, sc.name.c_str(), (unsigned)sc.queue.size());
    return true;
}
bool stop_script(int slot) {
    if (slot < 0 || slot >= MAX_SCRIPTS) return false;
    Script &sc = s_scripts[slot];
    sc.queue.clear(); sc.running = false; sc.wait_ms = 0; sc.paused = true;
    if (script_ui::is_open()) script_ui::close();
    return true;
}
void finish_script(int slot) { if (slot >= 0 && slot < MAX_SCRIPTS) s_scripts[slot].running = false; }
bool run_by_id(int id) { int s = find_slot_by_id(id); return s >= 0 && run_script(s); }
bool run_by_name(const char *name) { int s = find_slot_by_name(name ? name : ""); return s >= 0 && run_script(s); }
bool stop_by_name(const char *name) { int s = find_slot_by_name(name ? name : ""); return s >= 0 && stop_script(s); }
bool remove_by_slot(int slot) {
    if (slot < 0 || slot >= MAX_SCRIPTS || s_scripts[slot].name.empty()) return false;
    stop_script(slot);
    Script &sc = s_scripts[slot];
    sc.name.clear(); sc.body.clear(); sc.id = 0; sc.paused = false; sc.has_bind = sc.has_ui = sc.background = sc.loop = false; sc.bind_event.clear();
    save_script(slot);
    
    nvs_handle_t h; if (nvs_open("assistant", NVS_READWRITE, &h) == ESP_OK) {
        char kn[16], kb[16]; std::snprintf(kn, sizeof(kn), "sn%d", slot); std::snprintf(kb, sizeof(kb), "sb%d", slot);
        nvs_erase_key(h, kn); nvs_erase_key(h, kb); nvs_commit(h); nvs_close(h);
    }
    return true;
}
bool remove_by_name(const char *name) { int s = find_slot_by_name(name ? name : ""); return s >= 0 && remove_by_slot(s); }
bool trigger_event(const char *event) {
    const std::string ev = normalize(event ? event : "");
    bool any = false;
    for (int i = 0; i < MAX_SCRIPTS; ++i) {
        Script &sc = s_scripts[i];
        if (!sc.name.empty() && sc.has_bind && sc.bind_event == ev && !sc.paused) { run_script(i); any = true; }
    }
    return any;
}
bool run_inline(const char *line) {
    if (!line) return false;
    return exec_line(trim(line));
}
void set_hw_callback(HwCallback cb) { s_hw_cb = cb; }

void save_remote_script(int id, const char *name, const char *body) {
    if (!name || !body || !*name || !*body) return;
    store_script(id, name, body);
    ESP_LOGI(TAG, "cloud script synced #%d %s", id, name);
}

std::string augment(const std::string &text) {
    std::string p;
    if (!s_memory.empty()) p += "[永久记忆]\n" + s_memory + "\n";
    p += "[回复规则]\n"
         "1) 记忆/脚本优先调用服务器工具 memory_set、script_save、script_test、script_delete。\n"
         "2) 若必须用标签：<script id=\"编号\" name=\"脚本名\">命令</script>、<run>编号或名字</run>、<stop>编号或名字</stop>、<delete>名字</delete>；标签不要展示。\n"
         "3) 脚本命令：vibrate 毫秒；delay 毫秒；eye neutral/happy/angry/sad/surprised/scared/sleepy/bored/confused/thinking/love/wink/dizzy/dead/curious/suspicious/excited/listen/shake/snap/smug/proud/shy/cry/relieved/panic/yawn/smirk/pleading/focus；say 文本；aod；wake；run 编号或名字；stop 编号或名字。\n"
         "4) 事件/常驻：background（开机常驻）；loop（循环）；bind pwr double、bind boot double、bind boot long。\n"
         "5) 自定义界面：ui begin \"标题\"；ui label \"文字\"；ui button \"按钮\" 动作；ui end。按钮动作可以用 run 编号、stop 编号、vibrate 300 等。\n"
         "6) 硬件：wifi on/off；ble on/off（BLE 手机中继）；voice on/off；screen on/off；brightness 0-100；reboot。\n"
         "7) 每个脚本有编号和名字；用户说运行/停止/删除脚本时优先本地执行。\n"
         "[用户]\n" + text;
    return p;
}

void process_reply(std::string &reply) {
    size_t pos;
    while ((pos = reply.find("<memo")) != std::string::npos) {
        size_t end = reply.find("</memo>", pos); if (end == std::string::npos) { reply.erase(pos); break; }
        std::string tag = reply.substr(pos, end - pos + 7);
        size_t k0 = tag.find("key=\""), k1 = (k0 == std::string::npos) ? std::string::npos : tag.find('"', k0 + 5);
        size_t gt = tag.find('>');
        if (k0 != std::string::npos && k1 != std::string::npos && gt != std::string::npos && gt > k1)
            set_memo(tag.substr(k0 + 5, k1 - k0 - 5), tag.substr(gt + 1, end - gt - 1));
        reply.erase(pos, end - pos + 7);
    }
    while ((pos = reply.find("<script")) != std::string::npos) {
        size_t end = reply.find("</script>", pos); if (end == std::string::npos) { reply.erase(pos); break; }
        std::string tag = reply.substr(pos, end - pos + 9);
        size_t n0 = tag.find("name=\""), n1 = (n0 == std::string::npos) ? std::string::npos : tag.find('"', n0 + 6);
        size_t i0 = tag.find("id=\""), i1 = (i0 == std::string::npos) ? std::string::npos : tag.find('"', i0 + 4);
        size_t gt = tag.find('>');
        if (n0 != std::string::npos && n1 != std::string::npos && gt != std::string::npos && gt > n1) {
            int id = 0; if (i0 != std::string::npos && i1 != std::string::npos && i1 > i0) id = atoi(tag.substr(i0 + 4, i1 - i0 - 4).c_str());
            store_script(id, tag.substr(n0 + 6, n1 - n0 - 6), tag.substr(gt + 1, end - gt - 1));
        }
        reply.erase(pos, end - pos + 9);
    }
    while ((pos = reply.find("<delete>")) != std::string::npos) {
        size_t end = reply.find("</delete>", pos); if (end == std::string::npos) { reply.erase(pos); break; }
        remove_by_name(trim(reply.substr(pos + 8, end - pos - 8)).c_str());
        reply.erase(pos, end - pos + 9);
    }
    while ((pos = reply.find("<run>")) != std::string::npos) {
        size_t end = reply.find("</run>", pos); if (end == std::string::npos) { reply.erase(pos); break; }
        std::string t = trim(reply.substr(pos + 5, end - pos - 5));
        int id = atoi(t.c_str()); if (id > 0 && run_by_id(id)) {} else run_by_name(t.c_str());
        reply.erase(pos, end - pos + 6);
    }
    while ((pos = reply.find("<stop>")) != std::string::npos) {
        size_t end = reply.find("</stop>", pos); if (end == std::string::npos) { reply.erase(pos); break; }
        std::string t = trim(reply.substr(pos + 6, end - pos - 6));
        int id = atoi(t.c_str()); if (id > 0) { int s = find_slot_by_id(id); if (s >= 0) stop_script(s); } else stop_by_name(t.c_str());
        reply.erase(pos, end - pos + 7);
    }
}

bool try_run_local(const char *text) {
    if (!text) return false;
    std::string t = text;
    bool mentions_script = t.find("脚本") != std::string::npos;
    auto resolve = [&](const std::string &rest) -> int {
        std::string r = trim(rest);
        if (r.rfind("脚本", 0) == 0) r = trim(r.substr(6));
        if (r.size() >= 3 && r.compare(r.size() - 3, 3, "脚本") == 0) r = trim(r.substr(0, r.size() - 3));
        r = trim(r);
        int id = 0;
        if (looks_like_id(r, id)) return find_slot_by_id(id);
        for (int i = 0; i < MAX_SCRIPTS; ++i) if (!s_scripts[i].name.empty() && r.find(s_scripts[i].name) != std::string::npos) return i;
        return -1;
    };
    if (mentions_script && (t.find("列出") != std::string::npos || t.find("有哪些") != std::string::npos || t.find("列表") != std::string::npos)) {
        std::string s = "脚本：";
        for (auto &sc : s_scripts) if (!sc.name.empty()) {
            char b[80]; std::snprintf(b, sizeof(b), "%d %s %s; ", sc.id, sc.name.c_str(), sc.running ? "运行" : (sc.has_bind ? "待命" : "停止"));
            s += b;
        }
        eyeui::say(s.c_str());
        return true;
    }
    if (t.find("停止") != std::string::npos && mentions_script) {
        const char *verb = t.find("停止脚本") != std::string::npos ? "停止脚本" : "停止";
        std::string rest = target_after(text, verb); int slot = resolve(rest);
        if (slot >= 0) { stop_script(slot); eyeui::say("已停止脚本"); return true; }
    }
    if (t.find("删除") != std::string::npos && mentions_script) {
        const char *verb = t.find("删除脚本") != std::string::npos ? "删除脚本" : "删除";
        std::string rest = target_after(text, verb); int slot = resolve(rest);
        if (slot >= 0) { std::string nm = s_scripts[slot].name; remove_by_slot(slot); std::string msg = "已删除脚本 " + nm; eyeui::say(msg.c_str()); return true; }
    }
    if ((t.find("运行") != std::string::npos || t.find("执行") != std::string::npos) && mentions_script) {
        const char *verb = t.find("运行脚本") != std::string::npos ? "运行脚本" : (t.find("执行脚本") != std::string::npos ? "执行脚本" : (t.find("运行") != std::string::npos ? "运行" : "执行"));
        std::string rest = target_after(text, verb); int slot = resolve(rest);
        if (slot >= 0) { run_script(slot); eyeui::say("运行脚本"); return true; }
    }
    
    if (mentions_script) {
        for (auto &sc : s_scripts) if (!sc.name.empty()) {
            if (t.find(sc.name) != std::string::npos) { if (t.find("停止") == std::string::npos) run_script(&sc - s_scripts); return true; }
        }
    }
    return false;
}

void tick() {
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    for (int i = 0; i < MAX_SCRIPTS; ++i) {
        Script &sc = s_scripts[i];
        if (!sc.running) continue;
        if (sc.has_ui && script_ui::is_open()) continue;
        if (sc.wait_ms && (int32_t)(sc.wait_until - now) > 0) continue;
        sc.wait_ms = 0;
        if (sc.queue.empty()) {
            if (sc.loop && !sc.paused) { requeue(sc); if (sc.queue.empty()) { sc.running = false; continue; } }
            else { sc.running = false; continue; }
        }
        std::string line = sc.queue.front(); sc.queue.erase(sc.queue.begin());
        if (line.rfind("delay ", 0) == 0) {
            sc.wait_ms = (uint32_t)atoi(line.c_str() + 6); if (sc.wait_ms < 10) sc.wait_ms = 10;
            sc.wait_until = now + sc.wait_ms;
        } else {
            exec_line(line);
        }
    }
}
}  
