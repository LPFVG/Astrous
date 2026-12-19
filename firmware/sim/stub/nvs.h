#pragma once
#include <stddef.h>
inline int sim_commits=0;
#include <stdint.h>
typedef int nvs_handle_t;
typedef int nvs_open_mode_t;
#define NVS_READONLY 0
#define NVS_READWRITE 1
inline int nvs_open(const char*,nvs_open_mode_t,nvs_handle_t* h){*h=0;return 0;}
inline int nvs_get_i32(nvs_handle_t,const char*,int32_t*){return -1;}
inline int nvs_set_i32(nvs_handle_t,const char*,int32_t){return 0;}
inline int nvs_commit(nvs_handle_t){sim_commits++;return 0;}
inline void nvs_close(nvs_handle_t){}
inline int nvs_get_str(nvs_handle_t,const char*,char*,size_t*){return -1;}
inline int nvs_set_str(nvs_handle_t,const char*,const char*){return 0;}
inline uint64_t sim_daily=0;
inline bool sim_fail_daily=false;
inline int nvs_get_u64(nvs_handle_t,const char*,uint64_t* value){
    *value=sim_daily;
    return sim_daily ? 0 : -1;
}
inline int nvs_set_u64(nvs_handle_t,const char*,uint64_t value){
    if (sim_fail_daily) return -1;
    sim_daily=value;
    return 0;
}
