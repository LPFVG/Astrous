#pragma once

#include "sdkconfig.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/sdmmc_host.h"
#include "driver/i2s_std.h"
#include "driver/i2s_tdm.h"
#include "bsp/config.h"
#include "bsp/display.h"
#include "esp_codec_dev.h"
#include "esp_lcd_touch.h"


#include "lvgl.h"
#include "esp_lvgl_port.h"

#ifdef __cplusplus
extern "C" {
#endif
esp_lcd_touch_handle_t bsp_touch_get_handle(void);
#ifdef __cplusplus
}
#endif




#define BSP_CAPS_DISPLAY        1
#define BSP_CAPS_TOUCH          1
#define BSP_CAPS_BUTTONS        0
#define BSP_CAPS_AUDIO          1
#define BSP_CAPS_AUDIO_SPEAKER  1
#define BSP_CAPS_AUDIO_MIC      1
#define BSP_CAPS_SDCARD         1
#define BSP_CAPS_IMU            0




#define BSP_I2C_SCL           (GPIO_NUM_14)
#define BSP_I2C_SDA           (GPIO_NUM_15)

#define BSP_I2S_SCLK          (GPIO_NUM_41)
#define BSP_I2S_MCLK          (GPIO_NUM_16)
#define BSP_I2S_LCLK          (GPIO_NUM_45)
#define BSP_I2S_DOUT          (GPIO_NUM_40)
#define BSP_I2S_DSIN          (GPIO_NUM_42)
#define BSP_POWER_AMP_IO      (GPIO_NUM_46)


#define BSP_LCD_CS        (GPIO_NUM_12)
#define BSP_LCD_PCLK      (GPIO_NUM_11)
#define BSP_LCD_DATA0     (GPIO_NUM_4)
#define BSP_LCD_DATA1     (GPIO_NUM_5)
#define BSP_LCD_DATA2     (GPIO_NUM_6)
#define BSP_LCD_DATA3     (GPIO_NUM_7)

#define BSP_LCD_BACKLIGHT     (GPIO_NUM_NC)
#define BSP_LCD_RST           (GPIO_NUM_8)
#define BSP_LCD_TOUCH_RST     (GPIO_NUM_9)
#define BSP_LCD_TOUCH_INT     (GPIO_NUM_38)


#define BSP_SD_D0            (GPIO_NUM_3)
#define BSP_SD_CMD           (GPIO_NUM_1)
#define BSP_SD_CLK           (GPIO_NUM_2)

#define LVGL_BUFFER_HEIGHT          (CONFIG_BSP_DISPLAY_LVGL_BUF_HEIGHT)

#ifdef __cplusplus
extern "C" {
#endif


#define BSP_I2C_NUM     CONFIG_BSP_I2C_NUM


esp_err_t bsp_i2c_init(void);


esp_err_t bsp_i2c_deinit(void);


i2c_master_bus_handle_t bsp_i2c_get_handle(void);




#define BSP_AUDIO_ES7210_MIC1_FL_MASK          (1U << 0)
#define BSP_AUDIO_ES7210_MIC2_FR_MASK          (1U << 1)
#define BSP_AUDIO_ES7210_MIC3_RE_MASK          (1U << 2)
#define BSP_AUDIO_ES7210_MIC4_NA_MASK          (1U << 3)
#define BSP_AUDIO_ES7210_CONNECTED_MIC_MASK    \
    (BSP_AUDIO_ES7210_MIC1_FL_MASK | BSP_AUDIO_ES7210_MIC2_FR_MASK | BSP_AUDIO_ES7210_MIC3_RE_MASK)
#define BSP_AUDIO_TDM_SLOT_COUNT                (4U)


esp_err_t bsp_audio_init(const i2s_std_config_t *i2s_config);


esp_err_t bsp_audio_init_tx_std_rx_tdm(const i2s_std_config_t *tx_config,
                                       const i2s_tdm_config_t *rx_config);


esp_err_t bsp_audio_init_voice_24k(void);


esp_err_t bsp_audio_deinit(void);


esp_codec_dev_handle_t bsp_audio_codec_speaker_init(void);


esp_codec_dev_handle_t bsp_audio_codec_microphone_init(void);


#define BSP_SPIFFS_MOUNT_POINT      CONFIG_BSP_SPIFFS_MOUNT_POINT


esp_err_t bsp_spiffs_mount(void);


esp_err_t bsp_spiffs_unmount(void);


#define BSP_SD_MOUNT_POINT      CONFIG_BSP_SD_MOUNT_POINT
extern sdmmc_card_t *bsp_sdcard;


esp_err_t bsp_sdcard_mount(void);


esp_err_t bsp_sdcard_unmount(void);


#define BSP_LCD_SPI_NUM            (SPI2_HOST)

#if (BSP_CONFIG_NO_GRAPHIC_LIB == 0)
#define BSP_LCD_DRAW_BUFF_SIZE     (BSP_LCD_H_RES * CONFIG_BSP_LCD_RGB_BOUNCE_BUFFER_HEIGHT)
#define BSP_LCD_DRAW_BUFF_DOUBLE   (0)


typedef struct {
    lvgl_port_cfg_t lvgl_port_cfg;  
    uint32_t        buffer_size;    
    uint32_t        trans_size;
    bool            double_buffer;  
    struct {
        unsigned int buff_dma: 1;    
        unsigned int buff_spiram: 1; 
    } flags;
} bsp_display_cfg_t;


lv_display_t *bsp_display_start(void);


lv_display_t *bsp_display_start_with_config(const bsp_display_cfg_t *cfg);


lv_indev_t *bsp_display_get_input_dev(void);


bool bsp_display_lock(uint32_t timeout_ms);


void bsp_display_unlock(void);


void bsp_display_rotate(lv_display_t *disp, lv_disp_rotation_t rotation);
#endif 

#ifdef __cplusplus
}
#endif
