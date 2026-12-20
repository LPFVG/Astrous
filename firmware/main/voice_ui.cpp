#include "voice_ui.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#include "bsp/esp-bsp.h"
#include "driver/i2s_tdm.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "model_path.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "chat_ui.h"
#include "eye_ui.h"
#include "anima_ui.h"

namespace {
constexpr const char *TAG = "VOICE";
constexpr int SR_RATE = 16000;
constexpr int REC_SECONDS = 5;
constexpr int REC_MAX = REC_SECONDS * SR_RATE;

esp_codec_dev_handle_t s_mic = nullptr;
const esp_wn_iface_t *s_wn = nullptr;
model_iface_data_t *s_wn_data = nullptr;
srmodel_list_t *s_models = nullptr;
int16_t *s_rec = nullptr;
int s_rec_len = 0;
bool s_recording = false;
uint32_t s_rec_at = 0;
volatile bool s_wake = false;
std::atomic<uint32_t> manualAt{0};
std::atomic<bool> s_running{false}, s_audio_active{false};

bool init_audio() {
    esp_err_t err = bsp_audio_init_voice_24k();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "24k i2s init: %s", esp_err_to_name(err));
        return false;
    }
    s_mic = bsp_audio_codec_microphone_init();
    if (!s_mic) { ESP_LOGE(TAG, "mic codec init failed"); return false; }
    esp_codec_dev_sample_info_t fs = {};
    fs.bits_per_sample = 16;
    fs.channel = 4;
    fs.channel_mask = 0;
    fs.sample_rate = 24000;
    fs.mclk_multiple = 256;
    if (esp_codec_dev_open(s_mic, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "mic open failed");
        return false;
    }
    esp_codec_dev_set_in_gain(s_mic, 30.0f);
    return true;
}

bool init_models() {
    s_models = esp_srmodel_init("model");
    if (!s_models) { ESP_LOGE(TAG, "srmodel init failed"); return false; }
    ESP_LOGI(TAG, "srmodel loaded: %d models", s_models->num);
    s_wn = esp_wn_handle_from_name("wn9_hiesp");
    if (!s_wn) { ESP_LOGE(TAG, "wakenet handle null"); return false; }
    s_wn_data = s_wn->create("wn9_hiesp", DET_MODE_90);
    if (!s_wn_data) { ESP_LOGE(TAG, "wakenet create failed"); return false; }
    ESP_LOGI(TAG, "WakeNet ready chunk=%d", s_wn->get_samp_chunksize(s_wn_data));
    return true;
}

void audio_task(void *) {
    const int wn_chunk = s_wn->get_samp_chunksize(s_wn_data);
    const int in_chunk = (wn_chunk * 3) / 2 + 2;
    int16_t *inter = (int16_t *)malloc((size_t)in_chunk * 4 * sizeof(int16_t));
    int16_t *mono = (int16_t *)malloc((size_t)wn_chunk * sizeof(int16_t));
    s_rec = (int16_t *)heap_caps_malloc((size_t)REC_MAX * sizeof(int16_t),
                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!inter || !mono || !s_rec) {
        ESP_LOGE(TAG, "audio buffers alloc failed");
        free(inter); free(mono); heap_caps_free(s_rec); s_rec=nullptr;
        s_running=false;
        s_audio_active=false;
        vTaskDelete(nullptr);
        return;
    }
    ESP_LOGI(TAG, "audio loops chunk=%d max=%d", wn_chunk, REC_MAX);
    bool stream=false,follow=false;
    while (s_running) {
        if (esp_codec_dev_read(s_mic, inter, in_chunk * 4 * (int)sizeof(int16_t)) != ESP_CODEC_DEV_OK) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        int peak[4] = {0, 0, 0, 0};
        for (int i = 0; i < in_chunk; ++i) {
            for (int c = 0; c < 4; ++c) {
                int v = inter[i * 4 + c];
                if (v < 0) v = -v;
                if (v > peak[c]) peak[c] = v;
            }
        }
        for (int i = 0; i < wn_chunk; ++i) {
            
            const int k = (i * 3) / 2 * 4;
            mono[i] = (int16_t)(((int32_t)inter[k] + (int32_t)inter[k + 2]) / 2);
        }

        const uint32_t tick = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
        if (!s_recording) anima_ui::sample_audio(peak[0],peak[2],inter,in_chunk);

        
        
        
        static bool connecting_hint = false;
        if (!s_recording && !chat_ui::ws_connected()) {
            if (!connecting_hint) {
                connecting_hint = true;
                chat_ui::set_voice_status("CONNECTING...");
            }
            continue;
        }
        connecting_hint = false;

        const uint32_t request=manualAt.exchange(0);
        const bool manual=request && tick-request<650;
        if (!s_recording && !chat_ui::is_busy() &&
            (manual || s_wn->detect(s_wn_data, mono) == WAKENET_DETECTED)) {
            ESP_LOGI(TAG, "WAKE: %s",manual ? "talk button" : "Hi ESP");
            s_wake = true;
            s_recording = true;
            s_rec_len = 0;
            stream=chat_ui::relaying();follow=manual;
            if (stream) chat_ui::start_audio_stream(manual);
            s_rec_at = tick;
            chat_ui::set_listening(true);
            eyeui::set_state(eyeui::ST_LISTEN);
            eyeui::set_expr(eyeui::EX_NEUTRAL);
            continue;
        }

        if (s_recording && (!chat_ui::ws_connected() || stream!=chat_ui::relaying())) {
            s_recording = false; s_wake = false;
            chat_ui::set_listening(false);
            chat_ui::set_voice_status("OFFLINE");
            eyeui::set_state(eyeui::ST_ARMED);
            eyeui::set_expr(eyeui::EX_NEUTRAL);
            continue;
        }
        if (s_recording) {
            eyeui::set_amplitude(std::max(peak[0], peak[2]) / 12000.f);
            const int room = REC_MAX - s_rec_len;
            const int n = std::min(wn_chunk, room);
            if (n > 0) {
                if (stream) chat_ui::send_audio_chunk(mono,n);
                else memcpy(s_rec + s_rec_len, mono, (size_t)n * sizeof(int16_t));
                s_rec_len += n;
            }
            if (s_rec_len >= REC_MAX || (tick - s_rec_at) > (REC_SECONDS + 1) * 1000) {
                s_recording = false;
                s_wake = false;
                chat_ui::set_listening(false);
                eyeui::set_state(eyeui::ST_THINK);
                if (stream) chat_ui::end_audio_stream();
                else chat_ui::ask_audio(s_rec, (size_t)s_rec_len,follow);
                if (!chat_ui::is_busy() && eyeui::state() == eyeui::ST_THINK)
                    eyeui::set_state(eyeui::ST_ARMED);
                ESP_LOGI(TAG, "record done %d samples", s_rec_len);
            }
        }
    }
    free(inter);
    free(mono);
    heap_caps_free(s_rec);
    s_rec = nullptr;
    if (s_recording) chat_ui::set_listening(false);
    s_recording=false; s_wake=false;
    s_rec_len=0;
    s_audio_active=false;
    vTaskDelete(nullptr);
}

}  

namespace voice_ui {
void set_text_callback(TextCallback) {}

void init() {
    if (s_running) return;
    if (s_mic || s_models) stop();
    if (!init_audio()) { ESP_LOGE(TAG, "audio init failed"); stop(); return; }
    if (!init_models()) { ESP_LOGE(TAG, "model init failed"); stop(); return; }
    s_running = true;
    s_audio_active=true;
    BaseType_t ok = xTaskCreatePinnedToCore(audio_task, "voice", 9216, nullptr, 4, nullptr, 0);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "audio task create failed");
        s_audio_active=false;
        stop();
        return;
    }
    ESP_LOGI(TAG, "voice free-speech pipeline started");
}

bool is_running() { return s_running; }

bool listen_once() {
    if (!s_running || !chat_ui::ws_connected() ||
        chat_ui::is_busy() || eyeui::state()!=eyeui::ST_ARMED) return false;
    manualAt=(uint32_t)(xTaskGetTickCount()*portTICK_PERIOD_MS);
    return true;
}
void stop() {
    manualAt=0;
    s_running=false;
    
    while (s_audio_active) vTaskDelay(1);
    if (s_mic) {
        esp_codec_dev_close(s_mic);
        s_mic = nullptr;
    }
    bsp_audio_deinit();
    if (s_wn_data && s_wn) {
        s_wn->destroy(s_wn_data);
        s_wn_data = nullptr;
    }
    if (s_models) {
        esp_srmodel_deinit(s_models);
        s_models = nullptr;
    }
    ESP_LOGI(TAG, "voice stopped");
}
}  
