













#pragma once

#include "sdkconfig.h"
#include "esp_err.h"
#include "esp_event.h"
#include "esp_hid_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "esp_hidd_transport.h"

ESP_EVENT_DECLARE_BASE(ESP_HIDD_EVENTS);        


typedef enum {
    ESP_HIDD_ANY_EVENT = ESP_EVENT_ANY_ID,      
    ESP_HIDD_START_EVENT = 0,                   
    ESP_HIDD_CONNECT_EVENT,                     
    ESP_HIDD_PROTOCOL_MODE_EVENT,               
    ESP_HIDD_CONTROL_EVENT,                     
    ESP_HIDD_OUTPUT_EVENT,                      
    ESP_HIDD_FEATURE_EVENT,                     
    ESP_HIDD_DISCONNECT_EVENT,                  
    ESP_HIDD_STOP_EVENT,                        
    ESP_HIDD_MAX_EVENT,                         
} esp_hidd_event_t;


struct esp_hidd_dev_s;
typedef struct esp_hidd_dev_s esp_hidd_dev_t;


typedef union {
    
    struct {
        esp_err_t status;                       
    } start;                                    

    
    struct {
        esp_err_t status;                       
    } stop;                                     

    
    struct {
        esp_hidd_dev_t *dev;                    
        esp_err_t status;                       
    } connect;                                  

    
    struct {
        esp_hidd_dev_t *dev;                    
        int reason;                             
        esp_err_t status;                       
    } disconnect;                               

    
    struct {
        esp_hidd_dev_t *dev;                    
        esp_hid_usage_t usage;                  
        uint16_t report_id;                     
        uint16_t length;                        
        uint8_t  *data;                         
        uint8_t map_index;                      
    } output;                                   

    
    struct {
        esp_hidd_dev_t *dev;                    
        esp_hid_usage_t usage;                  
        uint16_t report_id;                     
        uint16_t length;                        
        uint8_t  *data;                         
        uint8_t map_index;                      
        uint8_t trans_type;                     
        uint8_t report_type;                    
    } feature;                                  

    
    struct {
        esp_hidd_dev_t *dev;                    
        uint8_t protocol_mode;                  
        uint8_t map_index;                      
    } protocol_mode;                            

    
    struct {
        esp_hidd_dev_t *dev;                    
        uint8_t control;                        
        uint8_t map_index;                      
    } control;                                  

} esp_hidd_event_data_t;


esp_err_t esp_hidd_dev_init(const esp_hid_device_config_t *config, esp_hid_transport_t transport, esp_event_handler_t callback, esp_hidd_dev_t **dev);


esp_err_t esp_hidd_dev_deinit(esp_hidd_dev_t *dev);


esp_hid_transport_t esp_hidd_dev_transport_get(esp_hidd_dev_t *dev);


bool esp_hidd_dev_connected(esp_hidd_dev_t *dev);


esp_err_t esp_hidd_dev_battery_set(esp_hidd_dev_t *dev, uint8_t level);


esp_err_t esp_hidd_dev_input_set(esp_hidd_dev_t *dev, size_t map_index, size_t report_id, uint8_t *data, size_t length);


esp_err_t esp_hidd_dev_feature_set(esp_hidd_dev_t *dev, size_t map_index, size_t report_id, uint8_t *data, size_t length);


esp_err_t esp_hidd_dev_event_handler_register(esp_hidd_dev_t *dev, esp_event_handler_t callback, esp_hidd_event_t event);


esp_err_t esp_hidd_dev_event_handler_unregister(esp_hidd_dev_t *dev, esp_event_handler_t callback, esp_hidd_event_t event);

#ifdef __cplusplus
}
#endif
