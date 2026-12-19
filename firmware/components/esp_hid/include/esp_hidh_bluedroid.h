













#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "sdkconfig.h"

#if CONFIG_BLUEDROID_ENABLED

#include "esp_bt_defs.h"


esp_hidh_dev_t *esp_hidh_dev_open(esp_bd_addr_t bda, esp_hid_transport_t transport, uint8_t remote_addr_type);

#endif 

#ifdef __cplusplus
}
#endif
