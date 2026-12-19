#pragma once
typedef int esp_netif_t;
typedef struct { uint32_t addr; } esp_ip4_addr_t;
typedef struct { struct { esp_ip4_addr_t ip; } ip_info; } ip_event_got_ip_t;
#define IPSTR "%u.%u.%u.%u"
#define IP2STR(x) (unsigned)((x)->addr&255),(unsigned)(((x)->addr>>8)&255),(unsigned)(((x)->addr>>16)&255),(unsigned)(((x)->addr>>24)&255)

static inline esp_err_t esp_netif_init(){return ESP_OK;}
static inline esp_netif_t *esp_netif_create_default_wifi_sta(){return nullptr;}
