此为原作者使用生成式AI对项目进行脱敏提取优化代码后的产物，不代表原作者原版实际效果，滥用后果由二次开发者独自承担。

# Astrous 手表固件

ESP32-S3-Touch-AMOLED-2.06 的 ESP-IDF/LVGL 固件源码。包含旧白色表盘、LVGL 眼睛动效、页面 UI、语音/聊天/脚本接口等模块。

## 构建

```bash
export IDF_PATH=$HOME/esp/esp-idf
export IDF_PYTHON_ENV_PATH=$HOME/esp/idf-venv
export PATH=$HOME/esp/idf-venv/bin:$PATH
export PATH=$HOME/.espressif/tools/xtensa-esp-elf/esp-14.2.0_20241119/xtensa-esp-elf/bin:$PATH
export ESP_ROM_ELF_DIR=$HOME/.espressif/tools/esp-rom-elfs/20241011
export IDF_TOOLS_PATH=$HOME/.espressif
cd firmware
idf.py build
```

首次拉取需按 `components/`、ESP-IDF 和 Waveshare BSP 的说明准备 `managed_components`，并替换 `main/chat_ui.cpp` 中的服务器地址和 token 占位符。


---

# CyberEyesIDF

Official Waveshare ESP32-S3-Touch-AMOLED-2.06 BSP + LVGL 9.5 + esp_lcd_sh8601,
with the factory Brookesia UI removed. `main.cpp` starts the official display
pipeline directly and `eye_ui.cpp` owns the whole screen.

Verified on the board:

```
QMI8658 ready
PCF85063A ready
UI ready
panel=64fps eye=64fps refr=413.3ms flush=67.6ms
panel=63fps eye=63fps refr=558.5ms flush=84.5ms
```

Key performance settings:

- `BSP_LCD_DRAW_BUFF_SIZE` = 20 lines
- `double_buffer = 1`
- `LV_DEF_REFR_PERIOD = 10`
- `LV_DRAW_SW_DRAW_UNIT_CNT = 1`
- eye sprite `100x100`, `SPR=100`
- 8 ms forced canvas invalidate, 14 ms eye tick

Build (ESP-IDF 5.5.1 / Python 3.12):

```bash
. ~/esp/idf-venv/bin/activate
export IDF_PATH=$HOME/esp/esp-idf
export IDF_PYTHON_ENV_PATH=$HOME/esp/idf-venv
export PATH=$HOME/.espressif/tools/xtensa-esp-elf/esp-14.2.0_20241119/xtensa-esp-elf/bin:$PATH
export ESP_ROM_ELF_DIR=$HOME/.espressif/tools/esp-rom-elfs/20241011
export IDF_TOOLS_PATH=$HOME/.espressif
export IDF_SKIP_CHECK_SUBMODULES=1
idf.py build
idf.py -p /dev/ttyACM1 flash
```
