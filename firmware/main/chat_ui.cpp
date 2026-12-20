#include "chat_ui.h"
#include "anima_ui.h"
#include "ble_phone.h"
#include "esp_mac.h"
#include "voice_codec.h"
#include "ui_style.h"

#include <cstdio>
#include <cstring>
#include <mutex>
#include <atomic>
#include <string>
#include <vector>

#include "cJSON.h"
#include "mbedtls/base64.h"
#include "esp_log.h"
#include "esp_websocket_client.h"
#include "esp_crt_bundle.h"
#include <deque>
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "lvgl.h"

#include "eye_ui.h"
#include "v52_face.h"
#include "watch_face.h"
#include "reply_ui.h"
#include "activity.h"
#include "assistant.h"

namespace {

constexpr const char *TAG = "CHAT";
constexpr const char *WS_URI =
    "wss://astrous.ltd/ws?token=YOUR_RELAY_TOKEN";
constexpr const char *ASR_URI =
    "https://astrous.ltd/asr?token=YOUR_RELAY_TOKEN";
constexpr uint32_t CREAM = 0xF2EBDD;
constexpr uint32_t NAVY = 0x1F2A44;
extern "C" const lv_font_t cjk24;

esp_websocket_client_handle_t s_ws = nullptr;
bool socket_started=false;
std::mutex s_mu;
std::string s_reply;
std::atomic<bool> s_delta_pending{false};
std::atomic<bool> s_begin_pending{false}, s_reset_panel{false}, s_presenting{false};
std::atomic<bool> s_done{false};
std::atomic<bool> s_error{false};
std::mutex s_send_mu;
char s_error_text[160] = {};
bool s_stream_ready = false, s_follow_text = false;
std::atomic<bool> s_follow_audio{false};
bool s_partial_active = false;
std::atomic<bool> s_waiting_final{false};
std::atomic<uint32_t> s_waiting_at{0};
std::string s_stream_text;

std::mutex s_voice_mu;
char s_voice_msg[160] = {};
uint32_t s_voice_seq = 0;
uint32_t s_voice_seen = 0;
lv_obj_t *s_hint = nullptr;
lv_obj_t *s_hint_label = nullptr;
uint32_t s_hint_until = 0;
bool s_hint_persist = false;

std::atomic<bool> s_thinking{false};
std::atomic<bool> s_asr_busy{false}, via_phone{false}, phone_online{false};
VoiceEncoder encoder;
unsigned encoded_samples=0;
bool mic_failed=false;
bool mirroring=false;
bool send_frame(const char *json,int timeout) {
    if (!chat_ui::ws_connected()) return false;
    if (via_phone) return ble_phone::send_text(json);
    std::lock_guard<std::mutex> lock(s_send_mu);
    return esp_websocket_client_send_text(s_ws,json,strlen(json),pdMS_TO_TICKS(timeout))>0;
}


struct Packet {uint32_t epoch,at;std::string json;};
std::mutex queueLock;
std::deque<Packet> incomingAnima,outgoingAnima;
std::atomic<uint32_t> epoch{1};
TaskHandle_t animaWriter=nullptr;
bool directReady=false;
void resetDirect(){
    std::lock_guard<std::mutex> lock(queueLock);
    epoch++;
    incomingAnima.clear();outgoingAnima.clear();
}
void writeAnima(void *){
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        for(;;){
            Packet p;
            {
                std::lock_guard<std::mutex> lock(queueLock);
                if(outgoingAnima.empty())break;
                p=std::move(outgoingAnima.front());outgoingAnima.pop_front();
            }
            if(via_phone||epoch!=p.epoch||!chat_ui::ws_connected()||
                uint32_t(esp_timer_get_time()/1000)-p.at>1000)continue;
            esp_websocket_client_send_text(s_ws,p.json.c_str(),p.json.size(),pdMS_TO_TICKS(200));
        }
    }
}
void pollDirect(){
    static uint32_t lastEpoch=0,lastPing=0;
    if(via_phone)return;
    if(lastEpoch!=epoch.load()){
        lastEpoch=epoch.load();directReady=false;anima_ui::enable(false);
    }
    for(int i=0;i<5;i++){
        Packet p;
        {
            std::lock_guard<std::mutex> lock(queueLock);
            if(incomingAnima.empty())break;
            p=std::move(incomingAnima.front());incomingAnima.pop_front();
        }
        if(p.epoch!=lastEpoch)continue;
        auto f=cJSON_Parse(p.json.c_str());
        if(!f)continue;
        const char *kind=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(f,"type"));
        if(kind&&!strcmp(kind,"aw_ready")){
            directReady=cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(f,"on"));
            ESP_LOGI(TAG,"anima Wi-Fi ready=%d",int(directReady));
            anima_ui::enable(directReady,true);
        }else if(kind&&directReady){
            if(!strcmp(kind,"aw_mode"))anima_ui::sync_mode(f);
            else if(!strcmp(kind,"aw_act"))anima_ui::receive(f);
            else if(!strcmp(kind,"aw_story")||!strcmp(kind,"aw_failed"))anima_ui::story(f);
        }
        cJSON_Delete(f);
    }
    if(!directReady)return;
    if(lv_tick_elaps(lastPing)>60000){
        chat_ui::send_anima(R"({"type":"ping"})");lastPing=lv_tick_get();
    }
    anima_ui::tick();
}
lv_timer_t *s_timer = nullptr;

bool is_persistent_hint(const char *s) {
    if (!s) return false;
    return strcmp(s, "LISTENING...") == 0 || strcmp(s, "TRANSCRIBING...") == 0 ||
           strcmp(s, "THINKING...") == 0 || strcmp(s, "COMPOSING...") == 0 ||
           strcmp(s, "COMPACTING CONTEXT...") == 0 || strstr(s, "CHECKING") != nullptr;
}

const char *hint_text(const char *msg) {
    if (!strcmp(msg,"NO SPEECH")) return "没听清，请再说一次";
    if (!strcmp(msg,"OFFLINE") && via_phone) return "手机中继已断开";
    if (!strcmp(msg,"HEARD")) return "听到了";
    if (!strcmp(msg,"CONNECTING...")) return "正在连接";
    if (!strcmp(msg,"OFFLINE")) return "网络未连接";
    if (!strcmp(msg,"LISTENING...")) return "正在聆听";
    if (!strcmp(msg,"TRANSCRIBING...")) return "正在识别";
    if (!strcmp(msg,"THINKING...")) return "正在思考";
    if (!strcmp(msg,"COMPOSING...")) return "正在整理回复";
    if (!strcmp(msg,"COMPACTING CONTEXT...")) return "正在整理对话";
    if (!strcmp(msg,"ASR TIMEOUT")) return "识别超时，请再说一次";
    return msg;
}

void ensure_hint() {
    if (s_hint) return;
    s_hint = lv_obj_create(lv_layer_top());
    lv_obj_set_size(s_hint, 332, 52);
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -44);
    lv_obj_set_style_bg_color(s_hint, lv_color_hex(NAVY), 0);
    lv_obj_set_style_bg_opa(s_hint, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_hint, 0, 0);
    lv_obj_set_style_radius(s_hint, 26, 0);
    lv_obj_set_style_pad_all(s_hint, 0, 0);
    lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_CLICKABLE);
    s_hint_label = lv_label_create(s_hint);
    lv_label_set_text(s_hint_label, "");
    lv_obj_set_style_text_color(s_hint_label, lv_color_hex(CREAM), 0);
    lv_obj_set_style_text_font(s_hint_label, ui::body(), 0);
    lv_obj_set_size(s_hint_label, 304, 32);
    lv_obj_set_style_text_align(s_hint_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_move_to_index(s_hint,0);
    lv_label_set_long_mode(s_hint_label, LV_LABEL_LONG_DOT);
    lv_obj_center(s_hint_label);
    lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
}

void ui_timer(lv_timer_t *) {
    pollDirect();
    {
        bool ready = false,follow=false; std::string txt;
        { std::lock_guard<std::mutex> lock(s_mu); ready = s_stream_ready; if (ready) { txt = s_stream_text; follow=s_follow_text; s_stream_ready = false; s_stream_text.clear(); } }
        if (ready && !txt.empty()) {
            if(follow){s_asr_busy=false;anima_ui::transcript(txt.c_str());}
            else chat_ui::ask(txt.c_str());
        }
    }
    const uint32_t now = lv_tick_get();
    if (s_waiting_final && (uint32_t)(now - s_waiting_at.load()) > (via_phone ? 45000u : 10000u)) {
        s_waiting_final = false; s_partial_active = false;
        chat_ui::set_voice_status("ASR TIMEOUT");
        eyeui::set_state(eyeui::ST_ARMED);
        eyeui::set_expr(eyeui::EX_NEUTRAL);
    }
    {
        char msg[sizeof(s_voice_msg)] = {};
        uint32_t seq = 0;
        {
            std::lock_guard<std::mutex> lock(s_voice_mu);
            std::snprintf(msg, sizeof(msg), "%s", s_voice_msg);
            seq = s_voice_seq;
        }
        if (seq != s_voice_seen) {
            s_voice_seen = seq;
            ensure_hint();
            ui::text(s_hint_label,hint_text(msg));
            v52_face::set_status(msg);
            if (msg[0]) lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
            s_hint_persist = is_persistent_hint(msg);
            s_hint_until = now + 900;
        }
        if (s_hint && !s_hint_persist && !s_partial_active && (int32_t)(now - s_hint_until) >= 0) {
            lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (s_reset_panel.exchange(false)) {
        reply_ui::clear();
        s_presenting=false;
    }
    if (s_delta_pending || s_done || s_error) {
        std::string text;
        bool final,error;
        {
            std::lock_guard<std::mutex> lock(s_mu);
            if (!s_delta_pending && !s_done && !s_error) return;
            error=s_error;
            final=s_done || error;
            if (error) text=s_error_text;
            else if (final) text.swap(s_reply);
            
            
            else text=s_reply.substr(0,s_reply.find('<'));
            s_presenting=true;
            s_delta_pending=s_done=s_error=s_begin_pending=false;
            s_thinking=false;
        }
        if (error) reply_ui::clear();
        reply_ui::receive(watchface::answer_layer(),text,final,now);
    }
    if (s_presenting) {
        if (s_hint) lv_obj_add_flag(s_hint,LV_OBJ_FLAG_HIDDEN);
        if (!reply_ui::update(now)) {
            s_presenting=false;
            v52_face::set_status("");
            eyeui::set_expr(eyeui::EX_NEUTRAL);
            eyeui::set_state(eyeui::ST_ARMED);
        }
    }
}

void send_scripts_request() {
    if (!chat_ui::ws_connected()) return;
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "scripts");
    cJSON *dev = cJSON_CreateObject();
    uint8_t mac[6] = {};
    if (esp_read_mac(mac,ESP_MAC_WIFI_STA) == ESP_OK) {
        char macs[18];
        std::snprintf(macs, sizeof(macs), "%02x:%02x:%02x:%02x:%02x:%02x",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        cJSON_AddStringToObject(dev, "mac", macs);
        cJSON_AddItemToObject(root, "device", dev);
    } else {
        cJSON_Delete(dev);
    }
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json) {
        send_frame(json,20);
        cJSON_free(json);
    }
}

void handle_frame(cJSON *root) {
    cJSON *type = cJSON_GetObjectItem(root, "type");
    if (cJSON_IsString(type)) {
        std::lock_guard<std::mutex> lock(s_mu);
        if (strcmp(type->valuestring,"mirror")==0) {
            if (s_thinking || s_waiting_final || (!mirroring && (s_done || s_delta_pending || !s_reply.empty()))) return;
            const char *kind=cJSON_GetStringValue(cJSON_GetObjectItem(root,"event"));
            const char *content=cJSON_GetStringValue(cJSON_GetObjectItem(root,"content"));
            if (kind && !strcmp(kind,"delta") && content) {
                if (!mirroring) { s_reset_panel=true; s_reply.clear(); mirroring=true; }
                if (s_reply.size()<4096) s_reply+=content;
                s_delta_pending=true;
                eyeui::set_state(eyeui::ST_SPEAK);
            } else if (kind && !strcmp(kind,"done") && mirroring) {
                
                mirroring=false;
                s_done=true;
            }
        } else if (strcmp(type->valuestring, "partial") == 0) {
            cJSON *content = cJSON_GetObjectItem(root, "content");
            if (cJSON_IsString(content) && content->valuestring[0]) { s_partial_active = true; chat_ui::set_voice_status(content->valuestring); }
        } else if (strcmp(type->valuestring, "asr_final") == 0) {
            cJSON *content = cJSON_GetObjectItem(root, "content");
            if (via_phone && !s_waiting_final) return;
            s_partial_active = false;
            s_waiting_final = false;
            chat_ui::set_listening(false);
            if (cJSON_IsString(content) && content->valuestring[0]) {
                s_stream_text = content->valuestring; s_follow_text=s_follow_audio.load(); s_stream_ready = true;
            } else {
                chat_ui::set_voice_status("NO SPEECH");
                eyeui::set_state(eyeui::ST_ARMED);
            }
        } else if (strcmp(type->valuestring, "start") == 0) {
            if (mirroring) { s_reply.clear(); s_reset_panel=true; mirroring=false; }
            s_begin_pending = true;
        } else if (strcmp(type->valuestring, "delta") == 0) {
            cJSON *content = cJSON_GetObjectItem(root, "content");
            if (cJSON_IsString(content)) {
                if (s_reply.size()<4096) {
                    s_reply+=content->valuestring;
                    s_delta_pending=true;
                }
                s_begin_pending = true;
            }
        } else if (strcmp(type->valuestring, "status") == 0) {
            cJSON *content = cJSON_GetObjectItem(root, "content");
            if (cJSON_IsString(content)) chat_ui::set_voice_status(content->valuestring);
        } else if (strcmp(type->valuestring, "scripts") == 0) {
            cJSON *arr = cJSON_GetObjectItem(root, "scripts");
            if (cJSON_IsArray(arr)) {
                cJSON *it = nullptr;
                cJSON_ArrayForEach(it, arr) {
                    cJSON *nm = cJSON_GetObjectItem(it, "name");
                    cJSON *bd = cJSON_GetObjectItem(it, "body");
                    cJSON *sid = cJSON_GetObjectItem(it, "id");
                    if (cJSON_IsString(nm) && cJSON_IsString(bd))
                        assistant::save_remote_script(cJSON_IsNumber(sid) ? sid->valueint : 0, nm->valuestring, bd->valuestring);
                }
            }
        } else if (strcmp(type->valuestring, "done") == 0) {
            assistant::process_reply(s_reply);
            s_done = true;
            send_scripts_request();
        } else if (strcmp(type->valuestring, "error") == 0) {
            s_waiting_final=false; s_partial_active=false;
            s_reply.clear(); mirroring=false;
            cJSON *msg = cJSON_GetObjectItem(root, "message");
            std::snprintf(s_error_text, sizeof(s_error_text), "%s",
                          cJSON_IsString(msg) ? msg->valuestring : "network error");
            s_error = true;
            s_begin_pending = true;
        }
    }
}

void ws_event(void *, esp_event_base_t, int32_t event_id, void *event_data) {
    if (via_phone) return;
    auto *data = (esp_websocket_event_data_t *)event_data;
    switch (event_id) {
        case WEBSOCKET_EVENT_CONNECTED:
            ESP_LOGI(TAG, "ws connected");
            resetDirect();
            chat_ui::send_anima(R"({"type":"aw_watch"})");
            send_scripts_request();
            break;
        case WEBSOCKET_EVENT_DISCONNECTED:
            ESP_LOGW(TAG, "ws disconnected");
            resetDirect();
            {
                std::lock_guard<std::mutex> lock(s_mu);
                if (!s_done && (s_thinking || !s_reply.empty())) {
                    std::snprintf(s_error_text,sizeof(s_error_text),"OFFLINE");
                    s_error=true;
                }
            }
            break;
        case WEBSOCKET_EVENT_ERROR:
            ESP_LOGE(TAG, "ws error");
            break;
        case WEBSOCKET_EVENT_DATA: {
            if (!data || data->op_code != 0x01 || !data->data_ptr || data->data_len <= 0) break;
            cJSON *root = cJSON_ParseWithLength(data->data_ptr, data->data_len);
            if (!root) break;
            const char *type=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"type"));
            if(type&&!strncmp(type,"aw_",3)){
                std::lock_guard<std::mutex> lock(queueLock);
                if(incomingAnima.size()<8 && data->data_len<=1024)
                    incomingAnima.push_back({epoch.load(),0,std::string(data->data_ptr,data->data_len)});
            }else handle_frame(root);
            cJSON_Delete(root);
            break;
        }
        default:
            break;
    }
}

}  

namespace chat_ui {
bool relaying() { return via_phone; }
bool send_anima(const char *json){
    if(!json||!ws_connected())return false;
    if(via_phone)return ble_phone::send_text(json);
    if(!animaWriter || strlen(json)>768)return false;
    {
        std::lock_guard<std::mutex> lock(queueLock);
        constexpr char sample[]=R"({"type":"aw")";
        if(outgoingAnima.size()>=6||(!outgoingAnima.empty()&&!strncmp(json,sample,sizeof(sample)-1)))return false;
        outgoingAnima.push_back({epoch.load(),uint32_t(esp_timer_get_time()/1000),json});
    }
    xTaskNotifyGive(animaWriter);
    return true;
}
void direct_socket(bool enable) {
    if (!s_ws || socket_started==enable) return;
    if (enable) socket_started=esp_websocket_client_start(s_ws)==ESP_OK;
    else if (esp_websocket_client_stop(s_ws)==ESP_OK) socket_started=false;
}
void relay_online(bool online) {
    if (phone_online.exchange(online)==online) return;
    if (online) { send_scripts_request(); return; }
    std::lock_guard<std::mutex> lock(s_mu);
    if (s_waiting_final || s_thinking || s_begin_pending || mirroring || !s_reply.empty()) {
        s_waiting_final=false;
        s_partial_active=false;
        mirroring=false;
        s_reply.clear();
        snprintf(s_error_text,sizeof(s_error_text),"手机中继已断开");
        s_error=true;
    }
}
void route_phone(bool enabled) {
    relay_online(false);
    if(via_phone!=enabled){
        if(directReady)anima_ui::enable(false);
        directReady=false;resetDirect();
    }
    via_phone=enabled;
}
void receive_relay(cJSON *frame) {
    if (via_phone && ble_phone::connected()) handle_frame(frame);
}

void init() {
    esp_websocket_client_config_t cfg = {};
    cfg.uri = WS_URI;
    cfg.task_stack=6144;
    cfg.buffer_size=2048;
    cfg.reconnect_timeout_ms = 3000;
    cfg.network_timeout_ms = 10000;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.disable_auto_reconnect = false;
    s_ws = esp_websocket_client_init(&cfg);
    if (!s_ws) {
        ESP_LOGE(TAG, "ws init failed");
        return;
    }
    if(xTaskCreate(writeAnima,"anima_tx",4608,nullptr,4,&animaWriter)!=pdPASS){
        animaWriter=nullptr;
        ESP_LOGE(TAG,"anima writer unavailable");
    }
    esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event, nullptr);
    if (!via_phone) direct_socket(true);
}

void start_ui_timer() {
    if (!s_timer) {
        s_timer = lv_timer_create(ui_timer, 20, nullptr);
    }
}

void set_listening(bool on) {
    {
        std::lock_guard<std::mutex> lock(s_voice_mu);
        std::snprintf(s_voice_msg, sizeof(s_voice_msg), "%s", on ? "LISTENING..." : "HEARD");
        s_voice_seq++;
    }
}

void set_voice_status(const char *text) {
    {
        std::lock_guard<std::mutex> lock(s_voice_mu);
        std::snprintf(s_voice_msg, sizeof(s_voice_msg), "%s", text ? text : "");
        s_voice_seq++;
    }
}

void ask_audio(const int16_t *pcm, size_t samples,bool follow) {
    if (!pcm || samples == 0) return;
    if (via_phone) {
        start_audio_stream(follow);
        for (size_t i=0;i<samples;i+=1024) send_audio_chunk(pcm+i,std::min<size_t>(1024,samples-i));
        end_audio_stream();
        return;
    }
    const uint32_t audioEpoch=epoch.load();
    s_asr_busy = true;
    if (!chat_ui::ws_connected()) {
        set_voice_status("OFFLINE");
        s_asr_busy = false;
        eyeui::set_state(eyeui::ST_ARMED);
        return;
    }
    const size_t bytes = samples * sizeof(int16_t);
    const size_t wav_len = 44 + bytes;
    uint8_t *wav = (uint8_t *)heap_caps_malloc(wav_len, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!wav) { set_voice_status("NO MEMORY"); s_asr_busy = false; return; }
    auto put32 = [&](size_t o, uint32_t v) {
        wav[o] = (uint8_t)v; wav[o+1] = (uint8_t)(v >> 8);
        wav[o+2] = (uint8_t)(v >> 16); wav[o+3] = (uint8_t)(v >> 24);
    };
    auto put16 = [&](size_t o, uint16_t v) {
        wav[o] = (uint8_t)v; wav[o+1] = (uint8_t)(v >> 8);
    };
    memcpy(wav, "RIFF", 4);
    put32(4, (uint32_t)(wav_len - 8));
    memcpy(wav + 8, "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);
    put16(22, 1);
    put32(24, 16000);
    put32(28, 16000 * 2);
    put16(32, 2);
    put16(34, 16);
    memcpy(wav + 36, "data", 4);
    put32(40, (uint32_t)bytes);
    memcpy(wav + 44, pcm, bytes);

    set_listening(false);
    set_voice_status("TRANSCRIBING...");
    esp_http_client_config_t cfg = {};
    cfg.url = ASR_URI;
    cfg.timeout_ms = 25000;
    cfg.buffer_size = 4096;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    char resp[1024] = {};
    bool ok = false;
    if (c) {
        esp_http_client_set_method(c, HTTP_METHOD_POST);
        esp_http_client_set_header(c, "Content-Type", "audio/wav");
        if (esp_http_client_open(c, (int)wav_len) == ESP_OK) {
            int wrote = esp_http_client_write(c, (const char *)wav, (int)wav_len);
            if (wrote == (int)wav_len) {
                esp_http_client_fetch_headers(c);
                int n = esp_http_client_read(c, resp, sizeof(resp) - 1);
                if (n > 0) { resp[n] = 0; ok = true; }
            }
        }
        esp_http_client_close(c);
        esp_http_client_cleanup(c);
    }
    heap_caps_free(wav);
    if (!ok) { set_voice_status("ASR FAILED"); s_asr_busy = false; return; }
    cJSON *root = cJSON_Parse(resp);
    if (!root) { set_voice_status("ASR BAD JSON"); s_asr_busy = false; return; }
    cJSON *t = cJSON_GetObjectItem(root, "text");
    std::string text = cJSON_IsString(t) ? t->valuestring : "";
    cJSON_Delete(root);
    if (text.empty()) { set_voice_status("NO SPEECH"); s_asr_busy = false; return; }
    set_voice_status("HEARD");
    if(follow){
        std::lock_guard<std::mutex> lock(s_mu);
        if(audioEpoch==epoch.load()&&!via_phone){
            s_stream_text=text;s_follow_text=true;s_stream_ready=true;
        }else s_asr_busy=false;
        return;
    }
    s_asr_busy = false;
    ask(text.c_str());
}

static void send_json_raw(const char *text, size_t len) {
    if (!chat_ui::ws_connected()) return;
    if (len) send_frame(text,20);
}

bool present_story(const char *text,int face) {
    if (!text || !*text || face<0 || face>=eyeui::EX_COUNT || is_busy())return false;
    const std::string tagged=std::string("[")+eyeui::motion::spec(eyeui::Expr(face)).name+"]"+text;
    set_voice_status("");
    s_presenting=true;
    reply_ui::start(watchface::answer_layer(),tagged,lv_tick_get());
    return true;
}

void start_audio_stream(bool follow) {
    s_follow_audio=follow;
    if (via_phone) {
        encoder={};
        encoded_samples=0;
        mic_failed=!send_frame(follow ? R"({"type":"mic_begin","follow":true})" : R"({"type":"mic_begin"})",20);
        return;
    }
    if (!chat_ui::ws_connected()) return;
    cJSON *root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "type", "audio_start");
    char *js = cJSON_PrintUnformatted(root); cJSON_Delete(root);
    if (js) { send_json_raw(js, strlen(js)); cJSON_free(js); }
}
void send_audio_chunk(const int16_t *pcm, size_t samples) {
    if (!pcm || !samples || !chat_ui::ws_connected()) return;
    if (via_phone) {
        if (mic_failed) return;
        std::vector<uint8_t> packed((samples+1)/2);
        encoder.pack(pcm,samples,packed.data());
        std::vector<unsigned char> data(4*((packed.size()+2)/3)+1);
        size_t written=0;
        if (mbedtls_base64_encode(data.data(),data.size(),&written,packed.data(),packed.size())) {
            mic_failed=true;
            return;
        }
        char header[112];
        snprintf(header,sizeof(header),R"({"type":"mic","offset":%u,"samples":%u,"data":")",
                 encoded_samples,(unsigned)samples);
        std::string json=header;
        json.append((const char*)data.data(),written);
        json+="\"}";
        mic_failed=!send_frame(json.c_str(),20);
        encoded_samples+=samples;
        return;
    }
    const size_t n = samples * sizeof(int16_t);
    char *b64 = (char *)heap_caps_malloc((n + 2) / 3 * 4 + 8, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!b64) return;
    size_t out = 0;
    if (mbedtls_base64_encode((unsigned char *)b64, (n + 2) / 3 * 4 + 8, &out, (const unsigned char *)pcm, n) == 0) {
        b64[out] = 0;  
        cJSON *root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "type", "audio"); cJSON_AddStringToObject(root, "pcm", b64);
        char *js = cJSON_PrintUnformatted(root); cJSON_Delete(root);
        if (js) { send_json_raw(js, strlen(js)); cJSON_free(js); }
    }
    heap_caps_free(b64);
}
bool ws_connected() {
    if (via_phone) return phone_online && ble_phone::connected();
    return s_ws && esp_websocket_client_is_connected(s_ws);
}

void end_audio_stream() {
    if (!chat_ui::ws_connected()) {
        set_voice_status("OFFLINE");
        eyeui::set_state(eyeui::ST_ARMED);
        return;
    }
    s_waiting_at = lv_tick_get();
    s_waiting_final = true;
    if (via_phone) {
        char msg[80];
        snprintf(msg,sizeof(msg),R"({"type":"mic_end","samples":%u})",encoded_samples);
        if (!mic_failed && encoded_samples && send_frame(msg,20)) set_voice_status("TRANSCRIBING...");
        else {
            s_waiting_final=false;
            eyeui::set_state(eyeui::ST_ARMED);
            set_voice_status("传输中断，请重试");
        }
        return;
    }
    cJSON *root = cJSON_CreateObject(); cJSON_AddStringToObject(root, "type", "audio_end");
    char *js = cJSON_PrintUnformatted(root); cJSON_Delete(root);
    if (js) { send_json_raw(js, strlen(js)); cJSON_free(js); }
}

void send_raw_json(const char *json) {
    if (!json) return;
    send_json_raw(json, strlen(json));
}

void mouse_move(int dx, int dy) {
    char b[96];
    const int n = std::snprintf(b, sizeof(b),
        "{\"type\":\"mouse\",\"action\":\"move\",\"dx\":%d,\"dy\":%d}", dx, dy);
    if (n > 0) send_json_raw(b, (size_t)n);
}

void mouse_click(int button) {
    char b[80];
    const int n = std::snprintf(b, sizeof(b),
        "{\"type\":\"mouse\",\"action\":\"click\",\"button\":%d}", button);
    if (n > 0) send_json_raw(b, (size_t)n);
}

bool is_busy() {
    return s_waiting_final || s_presenting || s_thinking || s_begin_pending || s_done || s_error || s_asr_busy;
}

void ask(const char *text) {
    if (!text || !*text) return;
    if (assistant::try_run_local(text)) {
        set_voice_status("RUNNING SCRIPT");
        eyeui::set_state(eyeui::ST_ARMED);
        return;
    }
    const std::string augmented = assistant::augment(text);
    {
        std::lock_guard<std::mutex> lock(s_mu);
        s_reply.clear();
        mirroring=false;
        s_delta_pending = false;
        s_reset_panel = true;
        s_done = false;
        s_error = false;
        s_begin_pending = false;
    }
    if (!chat_ui::ws_connected()) {
        set_voice_status("WS OFFLINE");
        eyeui::set_state(eyeui::ST_ARMED);
        eyeui::set_expr(eyeui::EX_NEUTRAL);
        s_thinking = false;
        return;
    }
    s_thinking = true;
    eyeui::set_state(eyeui::ST_THINK);
    eyeui::set_expr(eyeui::EX_NEUTRAL);
    set_voice_status("THINKING...");
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "type", "user");
    cJSON_AddStringToObject(root, "text", augmented.c_str());

    cJSON *dev = cJSON_CreateObject();
    char timestr[32] = "";
    const time_t now_t = time(nullptr);
    struct tm tmv = {};
    localtime_r(&now_t, &tmv);
    strftime(timestr, sizeof(timestr), "%Y-%m-%d %H:%M:%S", &tmv);
    cJSON_AddStringToObject(dev, "time", timestr);
    cJSON_AddStringToObject(dev, "model", "Astrous-2.06");
    uint8_t mac[6] = {};
    if (esp_read_mac(mac,ESP_MAC_WIFI_STA) == ESP_OK) {
        char macs[18];
        std::snprintf(macs, sizeof(macs), "%02x:%02x:%02x:%02x:%02x:%02x",
                      mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        cJSON_AddStringToObject(dev, "mac", macs);
    }
    cJSON_AddNumberToObject(dev, "uptime_s", (double)(esp_timer_get_time() / 1000000));
    cJSON_AddNumberToObject(dev, "free_heap", (double)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(dev, "free_psram", (double)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    wifi_ap_record_t ap = {};
    if (!via_phone && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
        cJSON_AddStringToObject(dev, "ssid", (const char *)ap.ssid);
        cJSON_AddNumberToObject(dev, "wifi_rssi", ap.rssi);
    }
    cJSON_AddItemToObject(root, "device", dev);
    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (json) {
        if (!send_frame(json,5000)) {
            s_thinking=false;
            set_voice_status("OFFLINE");
            eyeui::set_state(eyeui::ST_ARMED);
        }
        cJSON_free(json);
    }
}

}  
