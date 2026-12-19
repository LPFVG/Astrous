

#pragma once

#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_hid_common.h"

#ifdef __cplusplus
extern "C" {
#endif


struct esp_hidh_dev_s;
typedef struct esp_hidh_dev_s esp_hidh_dev_t;

ESP_EVENT_DECLARE_BASE(ESP_HIDH_EVENTS);


typedef enum {
    ESP_HIDH_ANY_EVENT = ESP_EVENT_ANY_ID,          
    ESP_HIDH_OPEN_EVENT = 0,                        
    ESP_HIDH_BATTERY_EVENT,                         
    ESP_HIDH_INPUT_EVENT,                           
    ESP_HIDH_FEATURE_EVENT,                         
    ESP_HIDH_CLOSE_EVENT,                           
    ESP_HIDH_START_EVENT,                           
    ESP_HIDH_STOP_EVENT,                            
    ESP_HIDH_CONN_REQUEST_EVENT,                    
    ESP_HIDH_MAX_EVENT,                             
} esp_hidh_event_t;


typedef union {
    
    struct {
        esp_err_t status;                           
    } start;                                         

    
    struct {
        esp_err_t status;                           
    } stop;                                        

    
    struct {
        esp_hidh_dev_t *dev;                        
        esp_err_t status;                           
    } open;                                         

    
    struct {
        esp_hidh_dev_t *dev;                        
        int reason;                                 
        esp_err_t status;                           
    } close;                                        

    
    struct {
        esp_hidh_dev_t *dev;                        
        uint8_t level;                              
        esp_err_t status;                           
    } battery;                                      

    
    struct {
        esp_hidh_dev_t *dev;                        
        esp_hid_usage_t usage;                      
        uint16_t report_id;                         
        uint16_t length;                            
        uint8_t *data;                              
        uint8_t map_index;                          
    } input;                                        

    
    struct {
        esp_hidh_dev_t *dev;                        
        esp_hid_usage_t usage;                      
        uint16_t report_id;                         
        uint16_t length;                            
        uint8_t *data;                              
        uint8_t map_index;                          
        esp_err_t status;                           
        esp_hid_trans_type_t trans_type;            
    } feature;                                      

    
    struct {
        esp_hid_transport_t trans_type;        
        esp_hid_address_t address;             
        const void *dev_info;                  
    } conn_request;

} esp_hidh_event_data_t;

typedef struct {
    esp_event_handler_t callback;
    uint16_t event_stack_size;
    void *callback_arg;
} esp_hidh_config_t;


esp_err_t esp_hidh_init(const esp_hidh_config_t *config);


esp_err_t esp_hidh_deinit(void);


esp_err_t esp_hidh_dev_close(esp_hidh_dev_t *dev);


esp_err_t esp_hidh_dev_free(esp_hidh_dev_t *dev);


bool esp_hidh_dev_exists(esp_hidh_dev_t *dev);


esp_err_t esp_hidh_dev_output_set(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, uint8_t *data, size_t length);


esp_err_t esp_hidh_dev_feature_set(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, uint8_t *data, size_t length);


esp_err_t esp_hidh_dev_feature_get(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, size_t max_len, uint8_t *data, size_t *length);


esp_err_t esp_hidh_dev_set_report(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type,
                                  uint8_t *data, size_t length);


esp_err_t esp_hidh_dev_get_report(esp_hidh_dev_t *dev, size_t map_index, size_t report_id, int report_type,
                                  size_t max_len);


esp_err_t esp_hidh_dev_get_idle(esp_hidh_dev_t *dev);


esp_err_t esp_hidh_dev_set_idle(esp_hidh_dev_t *dev, uint8_t idle_time);


esp_err_t esp_hidh_dev_get_protocol(esp_hidh_dev_t *dev);


esp_err_t esp_hidh_dev_set_protocol(esp_hidh_dev_t *dev, uint8_t protocol_mode);


void esp_hidh_dev_dump(esp_hidh_dev_t *dev, FILE *fp);


const uint8_t *esp_hidh_dev_bda_get(esp_hidh_dev_t *dev);


esp_hid_transport_t esp_hidh_dev_transport_get(esp_hidh_dev_t *dev);


const esp_hid_device_config_t *esp_hidh_dev_config_get(esp_hidh_dev_t *dev);


const char *esp_hidh_dev_name_get(esp_hidh_dev_t *dev);


const char *esp_hidh_dev_manufacturer_get(esp_hidh_dev_t *dev);


const char *esp_hidh_dev_serial_get(esp_hidh_dev_t *dev);


uint16_t esp_hidh_dev_vendor_id_get(esp_hidh_dev_t *dev);


uint16_t esp_hidh_dev_product_id_get(esp_hidh_dev_t *dev);


uint16_t esp_hidh_dev_version_get(esp_hidh_dev_t *dev);


uint16_t esp_hidh_dev_appearance_get(esp_hidh_dev_t *dev); 


esp_hid_usage_t esp_hidh_dev_usage_get(esp_hidh_dev_t *dev);


esp_err_t esp_hidh_dev_reports_get(esp_hidh_dev_t *dev, size_t *num_reports, esp_hid_report_item_t **reports);


esp_err_t esp_hidh_dev_report_maps_get(esp_hidh_dev_t *dev, size_t *num_maps, esp_hid_raw_report_map_t **maps);

#include "esp_hidh_transport.h"

#ifdef __cplusplus
}
#endif
