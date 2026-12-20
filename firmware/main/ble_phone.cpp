#include "ble_phone.h"

#include <cstdio>
#include <cstring>
#include "relay_buffer.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nimble/nimble_port.h"


#include "host/ble_hs.h"
#include "host/ble_att.h"
#include "host/ble_sm.h"
#if !NIMBLE_BLE_SM || defined(ble_sm_inject_io)
#error "Phone relay requires the NimBLE security manager and numeric comparison API"
#endif
#include <deque>
#include <string>
#include <mutex>
#include <algorithm>

extern "C" void ble_store_config_init(void);
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "esp_heap_caps.h"

namespace {
constexpr const char *TAG = "BLEPHONE";
constexpr const char *DEV_NAME = "Astrous Phone";
constexpr int MAX_MSG = 512;

const ble_uuid16_t kSvc = BLE_UUID16_INIT(0xFFE0);
const ble_uuid16_t kRx  = BLE_UUID16_INIT(0xFFE1);
const ble_uuid16_t kTx  = BLE_UUID16_INIT(0xFFE2);
uint16_t s_tx_handle = 0;
uint16_t s_rx_handle = 0;
std::atomic<uint16_t> s_conn{BLE_HS_CONN_HANDLE_NONE};
std::atomic<bool> s_running{false}, s_subscribed{false}, s_host_started{false};
using ble_phone::Link;
std::atomic<Link> state{Link::Starting};
std::atomic<const char *> error{"蓝牙启动失败"};
RelayBuffer inbox;
std::atomic<bool> secured{false};
std::atomic<int> pairing{-1};
std::atomic<bool> comparing{false};
std::atomic<uint32_t> session{0};
std::mutex tx_lock;
std::deque<std::string> outgoing;
size_t pending_bytes=0, offset=0;
void clear_transport() {
    std::lock_guard<std::mutex> guard(tx_lock);
    outgoing.clear();
    pending_bytes=offset=0;
    session.fetch_add(1);
}
void update_link() {
    state=secured && s_subscribed ? Link::Ready : Link::Subscribing;
}
uint8_t s_addr_type = 0;

void clear_link() {
    s_conn=BLE_HS_CONN_HANDLE_NONE;
    s_subscribed=false;
    secured=false;
    comparing=false;
    pairing=-1;
    clear_transport();
}

int gatt_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)arg;
    if (ctxt->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
        const int n = OS_MBUF_PKTLEN(ctxt->om);
        if (n <= 0 || n >= MAX_MSG) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        char tmp[MAX_MSG];
        uint16_t outlen = 0;
        if (ble_hs_mbuf_to_flat(ctxt->om, tmp, sizeof(tmp) - 1, &outlen) != 0) return BLE_ATT_ERR_UNLIKELY;
        if (!ble_phone::connected() || conn!=s_conn || attr!=s_rx_handle) return BLE_ATT_ERR_UNLIKELY;
        return inbox.push(tmp,outlen) ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR) {
        const char *v = "Astrous Phone Relay";
        return os_mbuf_append(ctxt->om, v, strlen(v)) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
    }
    return BLE_ATT_ERR_UNLIKELY;
}

const struct ble_gatt_svc_def kSvcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &kSvc.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &kRx.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_AUTHEN,
                .val_handle = &s_rx_handle,
            },
            {
                .uuid = &kTx.u,
                .access_cb = gatt_access,
                .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ,
                .val_handle = &s_tx_handle,
            },
            {0},
        },
    },
    {0},
};

bool fail(const char *stage, int rc, const char *description) {
    const auto caps=MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGE(TAG,"%s rc=%d internal=%u largest=%u",stage,rc,
             (unsigned)heap_caps_get_free_size(caps),(unsigned)heap_caps_get_largest_free_block(caps));
    error=description;
    state=Link::Failed;
    return false;
}

void advertise();
int gap_event(ble_gap_event *ev,void *) {
    if (!s_running) return 0;
    switch (ev->type) {
        case BLE_GAP_EVENT_CONNECT:
            ESP_LOGI(TAG,"connect status=%d handle=%u",ev->connect.status,ev->connect.conn_handle);
            if (ev->connect.status) { advertise(); break; }
            state=Link::Subscribing;
            s_conn=ev->connect.conn_handle;
            secured=false;
            s_subscribed=false;
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            ESP_LOGI(TAG,"disconnect reason=0x%x secure=%d subscribed=%d",
                     ev->disconnect.reason,int(secured.load()),int(s_subscribed.load()));
            clear_link();
            advertise();
            break;
        case BLE_GAP_EVENT_PASSKEY_ACTION:
            ESP_LOGI(TAG,"pairing action=%u",ev->passkey.params.action);
            if (ev->passkey.params.action==BLE_SM_IOACT_NUMCMP) {
                comparing=true;
                pairing=ev->passkey.params.numcmp;
            } else ble_gap_terminate(ev->passkey.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
            break;
        case BLE_GAP_EVENT_PARING_COMPLETE:
            ESP_LOGI(TAG,"pairing complete status=0x%x",ev->pairing_complete.status);
            break;
        case BLE_GAP_EVENT_REPEAT_PAIRING: {
            
            ble_gap_conn_desc peer={};
            if (ble_gap_conn_find(ev->repeat_pairing.conn_handle,&peer)) return BLE_GAP_REPEAT_PAIRING_IGNORE;
            int rc=ble_store_util_delete_peer(&peer.peer_id_addr);
            ESP_LOGI(TAG,"replacement bond requested, store status=%d",rc);
            if (rc) return BLE_GAP_REPEAT_PAIRING_IGNORE;
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        }
        case BLE_GAP_EVENT_ENC_CHANGE: {
            if (ev->enc_change.conn_handle!=s_conn) break;
            pairing=-1;
            comparing=false;
            ble_gap_conn_desc peer={};
            int rc=ble_gap_conn_find(ev->enc_change.conn_handle,&peer);
            ESP_LOGI(TAG,"security status=0x%x lookup=%d encrypted=%u authenticated=%u bonded=%u",
                     ev->enc_change.status,rc,peer.sec_state.encrypted,peer.sec_state.authenticated,
                     peer.sec_state.bonded);
            secured=ev->enc_change.status==0 && !rc &&
                    peer.sec_state.encrypted && peer.sec_state.authenticated;
            if (!secured) ble_gap_terminate(ev->enc_change.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
            update_link();
            break;
        }
        case BLE_GAP_EVENT_SUBSCRIBE:
            if (ev->subscribe.conn_handle==s_conn && ev->subscribe.attr_handle==s_tx_handle) {
                s_subscribed=ev->subscribe.cur_notify!=0;
                ESP_LOGI(TAG,"notifications enabled=%d reason=%u secure=%d",
                         int(s_subscribed.load()),ev->subscribe.reason,int(secured.load()));
                if (s_subscribed && !secured && !comparing) {
                    int rc=ble_gap_security_initiate(ev->subscribe.conn_handle);
                    ESP_LOGI(TAG,"restore security rc=%d",rc);
                }
                if (!s_subscribed) clear_transport();
                update_link();
            }
            break;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            advertise();
            break;
        default: break;
    }
    return 0;
}

void advertise() {
    if (!s_running || s_conn!=BLE_HS_CONN_HANDLE_NONE || ble_gap_adv_active()) return;
    ble_hs_adv_fields fields={};
    fields.flags=BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name=(const uint8_t *)DEV_NAME;
    fields.name_len=strlen(DEV_NAME);
    fields.name_is_complete=1;
    fields.uuids16=&kSvc;
    fields.num_uuids16=1;
    fields.uuids16_is_complete=1;
    
    
    static constexpr uint8_t marker[]={0xe0,0xff,'W','1'};
    fields.svc_data_uuid16=marker;
    fields.svc_data_uuid16_len=sizeof(marker);
    int rc=ble_gap_adv_set_fields(&fields);
    if (rc) { fail("adv fields",rc,"广播数据设置失败"); return; }
    ble_gap_adv_params params={};
    params.conn_mode=BLE_GAP_CONN_MODE_UND;
    params.disc_mode=BLE_GAP_DISC_MODE_GEN;
    params.itvl_min=160; 
    params.itvl_max=240;
    rc=ble_gap_adv_start(s_addr_type,nullptr,BLE_HS_FOREVER,&params,gap_event,nullptr);
    if (rc) { fail("adv start",rc,"广播启动失败"); return; }
    state=Link::Advertising;
    ESP_LOGI(TAG,"advertising Astrous Phone service FFE0");
}
void on_sync() {
    int rc=ble_hs_util_ensure_addr(0);
    if (!rc) rc=ble_hs_id_infer_auto(0,&s_addr_type);
    if (rc) {
        fail("address",rc,"蓝牙地址初始化失败");
        return;
    }
    advertise();
}
void on_reset(int reason) {
    clear_link();
    fail("reset",reason,"蓝牙正在重置");
}
void host_task(void *) {
    nimble_port_run();
    
    s_host_started=false;
    vTaskDelete(nullptr);
}
} 
namespace ble_phone {
bool init() {
    if (s_running) return state!=Link::Failed;
    state=Link::Starting;
    if (s_host_started) return fail("busy",-1,"蓝牙尚未关闭");
    esp_err_t err=nimble_port_init();
    if (err!=ESP_OK) return fail("controller",err,err==ESP_ERR_NO_MEM ?
                                 "蓝牙控制器内存不足" : "蓝牙控制器初始化失败");
    clear_link();
    inbox.clear();
    ble_svc_gap_init();
    ble_svc_gatt_init();
    int rc=ble_svc_gap_device_name_set(DEV_NAME);
    if (!rc) rc=ble_gatts_count_cfg(kSvcs);
    if (!rc) rc=ble_gatts_add_svcs(kSvcs);
    if (rc) {
        nimble_port_deinit();
        return fail("GATT",rc,"蓝牙服务注册失败");
    }
    ble_hs_cfg.sm_io_cap=BLE_SM_IO_CAP_DISP_YES_NO;
    ble_hs_cfg.sm_bonding=1;
    ble_hs_cfg.sm_mitm=1;
    ble_hs_cfg.sm_sc=1;
    ble_hs_cfg.sm_sc_only=1;
    ble_hs_cfg.sm_our_key_dist=BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist=ble_hs_cfg.sm_our_key_dist;
    ble_store_config_init();
    ble_hs_cfg.sync_cb=on_sync;
    ble_hs_cfg.reset_cb=on_reset;
    ble_hs_cfg.store_status_cb=ble_store_util_status_rr;
    s_running=true;
    s_host_started=true;
    if (xTaskCreatePinnedToCore(host_task,"blephone",CONFIG_BT_NIMBLE_TASK_STACK_SIZE,nullptr,
                               configMAX_PRIORITIES-4,nullptr,CONFIG_BT_NIMBLE_PINNED_TO_CORE)!=pdPASS) {
        s_host_started=false;
        s_running=false;
        nimble_port_deinit();
        return fail("host task",-1,"蓝牙任务内存不足");
    }
    return true;
}
bool stop() {
    if (!s_running.exchange(false)) return true;
    if (nimble_port_stop()!=0) { s_running=true; return false; }
    while (s_host_started) vTaskDelay(1);
    clear_link();
    inbox.clear();
    
    return nimble_port_deinit()==ESP_OK;
}

bool connected() { return s_running && s_conn!=BLE_HS_CONN_HANDLE_NONE && s_subscribed && secured; }
Link link() { return state; }
const char *failure() { return error; }

uint32_t generation() { return session.load(); }
int pairing_code() { return pairing.load(); }
void confirm(int code,bool accept) {
    const auto handle=s_conn.load();
    if (code<0 || !pairing.compare_exchange_strong(code,-1)) {
        ESP_LOGW(TAG,"stale numeric comparison");
        return;
    }
    ble_sm_io response={};
    response.action=BLE_SM_IOACT_NUMCMP;
    response.numcmp_accept=accept;
    int rc=ble_sm_inject_io(handle,&response);
    ESP_LOGI(TAG,"comparison accepted=%d rc=%d",int(accept),rc);
    if (rc && s_conn==handle && !secured) ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
}



bool send_text(const char *s) {
    if (!s || !*s || !connected()) return false;
    size_t n=strlen(s);
    std::lock_guard<std::mutex> guard(tx_lock);
    if (!connected() || n>65535 || pending_bytes+n+1>98304) return false;
    
    constexpr char sensePrefix[]=R"({"type":"aw")";
    if (pending_bytes && !strncmp(s,sensePrefix,sizeof(sensePrefix)-1)) return false;
    outgoing.emplace_back(s);
    outgoing.back().push_back('\n');
    pending_bytes+=n+1;
    return true;
}
void pump() {
    if (!connected()) return;
    auto handle=s_conn.load();
    int room=ble_att_mtu(handle)-3;
    if (room<=0) return;
    for (int i=0;i<8 && connected();i++) {
        auto epoch=session.load();
        size_t n;
        os_mbuf *packet;
        {
            std::lock_guard<std::mutex> guard(tx_lock);
            if (outgoing.empty()) return;
            const auto &line=outgoing.front();
            n=std::min<size_t>(room,line.size()-offset);
            packet=ble_hs_mbuf_from_flat(line.data()+offset,n);
        }
        
        if (!packet || ble_gatts_notify_custom(handle,s_tx_handle,packet)) return;
        std::lock_guard<std::mutex> guard(tx_lock);
        if (session!=epoch || outgoing.empty()) return;
        pending_bytes-=n;
        offset+=n;
        if (offset==outgoing.front().size()) { outgoing.pop_front(); offset=0; }
    }
}
bool poll(char *out,int maxlen) { return inbox.read(out,maxlen); }
} 
