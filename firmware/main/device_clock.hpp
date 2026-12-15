#pragma once
#include "clock_rules.hpp"
#include <M5Unified.h>
#include <atomic>
#include <ctime>
#include <sys/time.h>
#include "esp_sntp.h"

namespace pulseClock {
// M5.begin() restores the RX8130 to the system clock in UTC. All display
// conversions are explicit so that certificate validation keeps using UTC.
enum class Source { Device, Network, Manual };
inline std::atomic<Source> source{Source::Device};
inline std::atomic<uint32_t> syncCount{0};
inline std::atomic<bool> writeRtc{false}, resync{false}, rtcFailed{false};
inline int zone=defaultZone; // only the UI thread accesses this
inline bool ready(){return valid(time(nullptr));}
inline bool local(tm &out,int offset) {
    time_t now=time(nullptr);
    if(!valid(now)) return false;
    now+=offset*60;
    return gmtime_r(&now,&out)!=nullptr;
}
inline bool setManual(int64_t utc) {
    if(!valid(utc)) return false;
    timeval tv{};
    tv.tv_sec=utc;
    if(settimeofday(&tv,nullptr)!=0) return false;
    source=Source::Manual;
    writeRtc=true;
    return true;
}
inline void onSync(timeval *tv) {
    if(tv && valid(tv->tv_sec)) {
        source=Source::Network;
        writeRtc=true;
        ++syncCount;
    }
}
// Called on the touch/power task, never in the TCP/IP callback.
inline void serviceRtc() {
    if(!writeRtc.exchange(false)) return;
    time_t now=time(nullptr);
    tm utc{};
    rtcFailed=!valid(now) || !gmtime_r(&now,&utc) || !M5.Rtc.isEnabled() || !M5.Rtc.setDateTime(&utc);
}
// Called by the Wi-Fi worker on a fresh IP or explicit retry. SNTP then
// continues on the TCP/IP task even with no telemetry URL or USB attached.
inline void serviceNetwork() {
    static bool started=false;
    if(!resync.exchange(false)) return;
    if(started) esp_sntp_stop();
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0,"ntp.aliyun.com");
    esp_sntp_setservername(1,"time.cloudflare.com");
    esp_sntp_setservername(2,"pool.ntp.org");
    esp_sntp_set_time_sync_notification_cb(onSync);
    esp_sntp_init();
    started=true;
}
} // namespace pulseClock
