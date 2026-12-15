#pragma once
#include "dashboard.hpp"

// A USB-only visual test. No real SSID enters the benchmark or its output.
// Run synchronously on the UI task so no test row can be selected.
inline string benchmarkScroll() {
    namespace wl=wifiList;
    using namespace ui;
    if(page>=4 || !accelerated || !motion::worker || !motion::scans ||
        fw::action!=fw::Action::Idle || net::scanning || !wl::ensure()) return "BUSY";
    motion::pause();
    const auto saved=net::found;
    auto oldView=setup::view;
    auto old=screen;
    auto oldNote=setup::note;
    net::AP rows[32]{};
    for(int i=0;i<32;i++) {
        snprintf(rows[i].ssid,sizeof(rows[i].ssid),"DEMO   /   Lab network %02d",i+1);
        rows[i].secured=true;
        rows[i].rssi=-38-i;
    }
    net::found={rows,32,ESP_OK};
    setup::view=setup::Page::Wireless;
    setup::note="DEMO   /   32 SSIDs";
    setup::dirty=false;
    wl::reset(32);
    screen=views[4].canvas;
    fillArea(0,0,W,H,bg);
    text(64,46,"Pulse    /    Wi-Fi    /    DEMO",28,mint,980,Left,bg);
    setup::wireless();
    auto prep=esp_timer_get_time();
    bool ok=present() && cacheWifi();
    while(ok && esp_timer_get_time()-prep<500000 && warmWifi()) vTaskDelay(1);
    int prepMs=(esp_timer_get_time()-prep)/1000;
    wl::down();
    auto t0=esp_timer_get_time();
    uint32_t initial=motion::scans;
    while(ok && esp_timer_get_time()-t0<2000000) {
        float t=float(esp_timer_get_time()-t0)/2000000.f;
        int y=int((wl::maximum-1)*t);
        wl::drag(y-wl::offset);
        scrollWifi();
        ok=!setup::dirty;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    uint32_t scans=motion::scans-initial;
    uint32_t elapsed=esp_timer_get_time()-t0;
    int mismatches=0;
    wl::offset=wl::shown;
    setup::prepareRows();
    auto src=static_cast<const uint16_t*>(wl::strip->getBuffer());
    for(int y=0;y<wl::height;y+=3) for(int x=64;x<1200;x+=5) {
        auto expected=__builtin_bswap16(src[((y+wl::shown)%wl::span)*W+x]);
        if(motion::fb[motion::offset(x,wl::top+y)]!=expected) mismatches++;
    }
    auto result=fmt("ok=%d frames=%u scans=%u us=%u worst_us=%u mismatch=%d warm_ms=%d",int(ok && !mismatches),
        unsigned(wl::frames),unsigned(scans),unsigned(elapsed),unsigned(wl::slowest),mismatches,prepMs);
    net::found=saved;setup::view=oldView;setup::note=oldNote;
    wl::reset(saved.count);wl::shown=0;
    screen=old;
    present();
    if(touchQueue) xQueueReset(touchQueue);
    motion::resume(history,false,false,true);
    return result;
}
