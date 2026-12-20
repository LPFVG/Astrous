idf_component_register(
    SRCS "anima_ui.cpp" "main.cpp" "eye_rig_v2.cpp" "eye_v2_render.cpp" "v52_face.cpp" "eye_ui.cpp" "eye_motion.cpp" "eye_raster.cpp" "watch_face.cpp" "dial_hands.cpp" "wifi_ui.cpp" "voice_ui.cpp" "chat_ui.cpp" "reply_ui.cpp" "time_tools.cpp" "haptic.cpp" "ble_mouse.cpp" "ble_phone.cpp" "esp_hid_gap.c" "battery.cpp" "activity.cpp" "assistant.cpp" "script_ui.cpp" "proximity.cpp" "settings_ui.cpp" "relay_ui.cpp" "messages_ui.cpp" "fonts/ui_18.c" "fonts/ui_30.c" "fonts/dial_font_44.c" "fonts/cjk24.c" "fonts/dial_font_24.c" "fonts/cjk30.c" "fonts/cjk18.c" "fonts/time_num60.c" "fonts/aod_num96.c"
    INCLUDE_DIRS "."
    REQUIRES waveshare__esp32_s3_touch_amoled_2_06 esp_hid bt esp_lvgl_port lvgl qmi8658 pcf85063a esp_timer esp_wifi esp_netif nvs_flash esp_event lwip espressif__esp-sr espressif__esp_websocket_client json esp_codec_dev esp_driver_i2s esp_driver_i2c esp_http_client esp_lcd_touch
)
