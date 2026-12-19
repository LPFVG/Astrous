

#pragma once

#ifdef __cplusplus
extern "C" {
#endif
#include "sdkconfig.h"

#if CONFIG_BT_NIMBLE_ENABLED

esp_hidh_dev_t *esp_hidh_dev_open(uint8_t *bda, esp_hid_transport_t transport, uint8_t remote_addr_type);
#endif 

#ifdef __cplusplus
}
#endif
