#pragma once
#include <atomic>
#include <cstring>
#include <algorithm>
#include "status.hpp"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_hosted.h"
#include "esp_sntp.h"
#include "lwip/inet.h"
#include "nvs_flash.h"

namespace net {
constexpr size_t maxFrame=15360;
inline int64_t ms(){return esp_timer_get_time()/1000;}
struct Credentials { char ssid[33],password[64],url[129],token[97]; };
struct Extra { char repo[145],proxy[129]; uint16_t port; uint8_t mode; };
struct AP { char ssid[33]; int8_t rssi; bool secured; };
struct Scan { AP *items; int count; esp_err_t result; };
inline Credentials config{};
inline Extra extra{};
inline QueueHandle_t incoming,settings,scans;
inline std::atomic<uint32_t> address{0};
inline std::atomic<int> response{0},stage{0},error{0},reason{0};
inline std::atomic<bool> usbActive{false},scanRequest{false},scanning{false};
inline bool storage=false;
inline Scan found{};
inline bool blob(const char *key,void *value,size_t size,bool write) {
    nvs_handle_t handle;
    if(!storage || nvs_open("pulse_v1",write?NVS_READWRITE:NVS_READONLY,&handle)!=ESP_OK) return false;
    size_t length=size;
    bool ok=write?(nvs_set_blob(handle,key,value,size)==ESP_OK && nvs_commit(handle)==ESP_OK):
                  (nvs_get_blob(handle,key,value,&length)==ESP_OK && length==size);
    nvs_close(handle);
    return ok;
}
inline void load() {
    storage=nvs_flash_init()==ESP_OK;
    if(!blob("settings",&config,sizeof(config),false)) config={};
    if(!blob("extra2",&extra,sizeof(extra),false)) extra={};
    config.ssid[32]=config.password[63]=config.url[128]=config.token[96]=0;
    extra.repo[144]=extra.proxy[128]=0;
    if(extra.mode>2) extra.mode=0;
}
inline bool save(Credentials next) {
    if(!blob("settings",&next,sizeof(next),true)) return false;
    config=next; response=0;
    xQueueOverwrite(settings,&config);
    return true;
}
inline bool saveExtra(Extra next) {
    if(!blob("extra2",&next,sizeof(next),true)) return false;
    extra=next;
    return true;
}
inline void event(void*,esp_event_base_t base,int32_t id,void *data) {
    if(base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        address=0; response=0;
        if(data) reason=static_cast<wifi_event_sta_disconnected_t*>(data)->reason;
    }
    if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        address=static_cast<ip_event_got_ip_t*>(data)->ip_info.ip.addr;
        reason=0;
    }
}
inline bool initWifi() {
    auto check=[](int step,esp_err_t status) {
        error=status; stage=step;
        return status==ESP_OK;
    };
    if(!check(1,esp_netif_init())) return false;
    auto events=esp_event_loop_create_default();
    if(events!=ESP_ERR_INVALID_STATE && !check(2,events)) return false;
    if(!check(3,esp_netif_create_default_wifi_sta()?ESP_OK:ESP_FAIL)) return false;
    if(!check(4,esp_hosted_init())) return false;
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();
    if(!check(5,esp_wifi_init(&init))) return false;
    if(!check(6,esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,event,nullptr))) return false;
    if(!check(7,esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,event,nullptr))) return false;
    return check(8,esp_wifi_set_mode(WIFI_MODE_STA)) && check(9,esp_wifi_set_storage(WIFI_STORAGE_RAM)) &&
           check(11,esp_wifi_start());
}
inline esp_err_t join(const Credentials &c) {
    wifi_config_t wifi{};
    memcpy(wifi.sta.ssid,c.ssid,strlen(c.ssid));
    memcpy(wifi.sta.password,c.password,strlen(c.password));
    wifi.sta.threshold.authmode=c.password[0]?WIFI_AUTH_WPA2_PSK:WIFI_AUTH_OPEN;
    wifi.sta.pmf_cfg.capable=true;
    auto r=esp_wifi_set_config(WIFI_IF_STA,&wifi);
    return r==ESP_OK?esp_wifi_connect():r;
}
inline void requestScan() {
    if(!scanning.exchange(true)) scanRequest=true;
}
inline bool receiveScan() {
    Scan result;
    if(!xQueueReceive(scans,&result,0)) return false;
    free(found.items);
    found=result;
    scanning=false;
    return true;
}
inline void scan() {
    Scan result{};
    wifi_scan_config_t options{};
    options.show_hidden=false;
    result.result=esp_wifi_scan_start(&options,true);
    uint16_t count=0;
    if(result.result==ESP_OK) result.result=esp_wifi_scan_get_ap_num(&count);
    if(result.result==ESP_OK && count) {
        auto rows=static_cast<wifi_ap_record_t*>(heap_caps_calloc(count,sizeof(wifi_ap_record_t),MALLOC_CAP_SPIRAM));
        result.items=static_cast<AP*>(heap_caps_calloc(count,sizeof(AP),MALLOC_CAP_SPIRAM));
        if(!rows || !result.items) result.result=ESP_ERR_NO_MEM;
        else result.result=esp_wifi_scan_get_ap_records(&count,rows);
        if(result.result==ESP_OK) for(int i=0;i<count;i++) {
            auto name=reinterpret_cast<char*>(rows[i].ssid);
            if(!*name) continue;
            bool secured=rows[i].authmode!=WIFI_AUTH_OPEN;
            bool duplicate=false;
            for(int j=0;j<result.count;j++)
                if(secured==result.items[j].secured && !strncmp(name,result.items[j].ssid,32)) duplicate=true;
            if(duplicate) continue;
            AP &ap=result.items[result.count++];
            memcpy(ap.ssid,name,32);
            ap.rssi=rows[i].rssi; ap.secured=secured;
        }
        free(rows);
    }
    if(result.result!=ESP_OK) esp_wifi_clear_ap_list();
    xQueueOverwrite(scans,&result);
}
struct Body { char *buffer; size_t size; };
inline esp_err_t receive(esp_http_client_event_t *e) {
    if (e->event_id==HTTP_EVENT_ON_DATA) {
        auto &body=*static_cast<Body*>(e->user_data);
        if (body.size+e->data_len>maxFrame) {body.size=maxFrame+1;return ESP_FAIL;}
        memcpy(body.buffer+body.size,e->data,e->data_len);body.size+=e->data_len;
    }
    return ESP_OK;
}
inline void worker(void*) {
    Credentials active{};
    bool ready=initWifi(),sync=false;
    Body body{static_cast<char*>(heap_caps_malloc(maxFrame+1,MALLOC_CAP_SPIRAM)),0};
    esp_http_client_handle_t client=nullptr;
    int64_t retry=0,poll=0;
    for(;;) {
        Credentials next;
        if(xQueueReceive(settings,&next,pdMS_TO_TICKS(70))) {
            if(ready && (strcmp(next.ssid,active.ssid) || strcmp(next.password,active.password))) {
                if(*active.ssid) esp_wifi_disconnect();
                address=0; reason=0; retry=0;
            }
            active=next; poll=0; response=0;
            if(client) {esp_http_client_cleanup(client);client=nullptr;}
        }
        if(!ready) {
            response=-2;
            if(scanRequest.exchange(false)) {Scan r{nullptr,0,ESP_FAIL};xQueueOverwrite(scans,&r);}
            continue;
        }
        if(scanRequest.exchange(false)) {
            if(!address && *active.ssid) { esp_wifi_disconnect(); vTaskDelay(pdMS_TO_TICKS(100)); }
            scan();
            retry=0;
        }
        if(!address) {
            if(*active.ssid && ms()>=retry) {error=join(active);stage=12;retry=ms()+10000;}
            continue;
        }
        if(!sync) {
            esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
            esp_sntp_setservername(0,"pool.ntp.org");
#if CONFIG_LWIP_SNTP_MAX_SERVERS > 1
            esp_sntp_setservername(1,"ntp.aliyun.com");
#endif
            esp_sntp_init();sync=true;
        }
        if(!*active.url || usbActive || ms()<poll || !body.buffer) continue;
        poll=ms()+1000;
        if(!client) {
            string endpoint=string(active.url)+"/v1/status";
            esp_http_client_config_t opts{};
            opts.url=endpoint.c_str();opts.timeout_ms=2000;opts.disable_auto_redirect=true;
            opts.event_handler=receive;opts.user_data=&body;
            client=esp_http_client_init(&opts);
            if(!client) {response=-3;continue;}
            if(*active.token) esp_http_client_set_header(client,"Authorization",(string("Bearer ")+active.token).c_str());
        }
        body.size=0;
        auto result=esp_http_client_perform(client);
        int status=result==ESP_OK?esp_http_client_get_status_code(client):-1;
        response=status;
        if(status==200 && body.size && body.size<=maxFrame && !uxQueueMessagesWaiting(settings)) {
            body.buffer[body.size]=0;
            xQueueOverwrite(incoming,body.buffer);
        }
        if(result!=ESP_OK) esp_http_client_close(client);
    }
}
inline void start() {
    incoming=xQueueCreate(1,maxFrame+1);
    settings=xQueueCreate(1,sizeof(Credentials));
    scans=xQueueCreate(1,sizeof(Scan));
    xQueueOverwrite(settings,&config);
    if(xTaskCreate(worker,"pulse-http",14336,nullptr,4,nullptr)!=pdPASS) response=-2;
}
} // namespace net
