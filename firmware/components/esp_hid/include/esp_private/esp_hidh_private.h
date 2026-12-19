

#pragma once

#include "esp_hidh.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sys/queue.h"
#include "esp_timer.h"
#if CONFIG_BT_NIMBLE_ENABLED
#include "nimble/ble.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif


typedef struct esp_hidh_dev_report_s {
    struct esp_hidh_dev_report_s *next;
    uint8_t map_index;      
    uint8_t report_id;      
    uint8_t report_type;    
    uint8_t protocol_mode;  
    size_t value_len;       
    esp_hid_usage_t usage;  
    
    uint16_t handle;        
    uint16_t ccc_handle;    
    uint8_t permissions;    
} esp_hidh_dev_report_t;


struct esp_hidh_dev_s {
    esp_hid_address_t       addr;
    esp_hid_device_config_t config;
    esp_hid_usage_t         usage;
    esp_hid_transport_t     transport;      
    esp_hid_trans_type_t    trans_type;     
    esp_timer_handle_t      trans_timer;    
    uint8_t                 report_type;    
    uint8_t                 report_id;      
#if CONFIG_BT_NIMBLE_ENABLED
    uint8_t                 *protocol_mode;  
#else
    uint8_t                 protocol_mode;  
#endif
    bool                    connected;      
    bool                    opened;         
    bool                    added;          
    bool                    is_orig;        
    bool                    in_use;         
    int                     status;         

    size_t                  reports_len;
    esp_hidh_dev_report_t   *reports;

    void                    *tmp;
    size_t                  tmp_len;

    SemaphoreHandle_t       semaphore;
    SemaphoreHandle_t       mutex;

    esp_err_t (*close)(esp_hidh_dev_t *dev);
    esp_err_t (*report_write)(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type, uint8_t *data, size_t len);
    esp_err_t (*report_read)(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type, size_t max_length, uint8_t *value, size_t *value_len);
    esp_err_t (*set_report)(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type, uint8_t *data, size_t len);
    esp_err_t (*get_idle)(esp_hidh_dev_t *dev);
    esp_err_t (*set_idle)(esp_hidh_dev_t *dev, uint8_t idle_time);
    esp_err_t (*get_protocol)(esp_hidh_dev_t *dev);
    esp_err_t (*set_protocol)(esp_hidh_dev_t *dev, uint8_t protocol_mode);
    void (*dump)(esp_hidh_dev_t *dev, FILE *fp);

    union {
#if CONFIG_BT_HID_HOST_ENABLED
        struct {
            uint8_t handle;
        } bt;
#endif 
#if CONFIG_GATTC_ENABLE
        struct {
            esp_ble_addr_type_t address_type;
            int conn_id;
            uint16_t appearance;
            uint16_t battery_handle;
            uint16_t battery_ccc_handle;
        } ble;
#endif 
#if CONFIG_BT_NIMBLE_ENABLED
        struct {
            uint8_t address_type;
            int conn_id;
            uint16_t appearance;
            uint16_t battery_handle;
            uint16_t battery_ccc_handle;
        } ble;
#endif
    };
    TAILQ_ENTRY(esp_hidh_dev_s) devices;
};




esp_event_loop_handle_t esp_hidh_get_event_loop(void);


esp_hidh_dev_t *esp_hidh_dev_malloc(void);


esp_err_t esp_hidh_dev_free_inner(esp_hidh_dev_t *dev);

#if CONFIG_BLUEDROID_ENABLED
esp_hidh_dev_t *esp_hidh_dev_get_by_bda(esp_bd_addr_t bda); 
esp_hidh_dev_t *esp_hidh_dev_get_by_handle(uint8_t handle); 
esp_hidh_dev_t *esp_hidh_dev_get_by_conn_id(uint16_t conn_id); 
#endif 
#if CONFIG_BT_NIMBLE_ENABLED
esp_hidh_dev_t *esp_hidh_dev_get_by_bda(uint8_t* bda); 
esp_hidh_dev_t *esp_hidh_dev_get_by_conn_id(uint16_t conn_id); 
#endif

esp_hidh_dev_report_t *esp_hidh_dev_get_report_by_id_type_proto(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type, uint8_t protocol_mode);
esp_hidh_dev_report_t *esp_hidh_dev_get_report_by_id_and_type(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type);
esp_hidh_dev_report_t *esp_hidh_dev_get_input_report_by_len_and_proto(esp_hidh_dev_t *dev, size_t len, int protocol_mode);
esp_hidh_dev_report_t *esp_hidh_dev_get_input_report_by_id_and_proto(esp_hidh_dev_t *dev, size_t report_id, int protocol_mode);
esp_hidh_dev_report_t *esp_hidh_dev_get_input_report_by_proto_and_data(esp_hidh_dev_t *dev, int protocol_mode,
                                                                       size_t len, const uint8_t *data, bool *has_report_id);
esp_hidh_dev_report_t *esp_hidh_dev_get_report_by_handle(esp_hidh_dev_t *dev, uint16_t handle);  
void esp_hidh_preprocess_event_handler(void *event_handler_arg, esp_event_base_t event_base, int32_t event_id,
                                       void *event_data);
void esp_hidh_postprocess_event_handler(void *event_handler_arg, esp_event_base_t event_base, int32_t event_id,
                                        void *event_data);
void esp_hidh_dev_lock(esp_hidh_dev_t *dev);
void esp_hidh_dev_unlock(esp_hidh_dev_t *dev);
void esp_hidh_dev_wait(esp_hidh_dev_t *dev);
void esp_hidh_dev_send(esp_hidh_dev_t *dev);
#ifdef __cplusplus
}
#endif
