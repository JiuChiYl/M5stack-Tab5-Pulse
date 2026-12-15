#pragma once
#include "graphics.hpp"
#include "esp_timer.h"

// Positions, drag distances and deceleration are independent of scan frequency.
// Keep a small circular cache of rows, independent of the number of APs.
namespace wifiList {
constexpr int top=200, row=64, visible=6, height=row*visible, slots=10;
inline int offset=0, maximum=0, destination=0, start=0, duration=0;
inline int64_t began=0, traceStart=0, lastMove=0, lastFrame=0;
inline float speed=0;
inline bool dragging=false, suppressTap=false, active=false;
inline uint32_t frames=0, slowest=0, elapsed=0, lastScan=0;
inline M5Canvas *strip=nullptr;
inline int key[slots]{}, nameEnd=0;
inline unsigned pending=0;
inline constexpr int span=slots*row;
// Allocate more portrait strips only for long lists. Entries beyond the
// budget reuse the oldest strip, without limiting the number of scan results.
constexpr int maxBanks=4;
inline void *nativeStrip[maxBanks]{};
inline int banks=0;
inline int ready[slots*maxBanks]{};
inline int bank(int index) {return (index/slots)%std::max(1,banks);}
inline bool cached(int index) {return ready[bank(index)*slots+index%slots]==index;}
inline void release() {
    while(banks) {free(nativeStrip[--banks]);nativeStrip[banks]=nullptr;}
    pending=0;
}
inline void invalidate() {
    std::fill_n(key,slots,-1);
    std::fill_n(ready,slots*maxBanks,-1);
    nameEnd=224;pending=0;
}
inline void reset(int count) {
    release();
    invalidate();
    offset=0; maximum=std::max(0,count-visible)*row;
    dragging=active=suppressTap=false;
    speed=0;
}
inline void startTrace() {
    began=traceStart=esp_timer_get_time();frames=elapsed=slowest=0;lastFrame=0;
}
inline void glide(int target,int ms) {
    start=offset;
    destination=std::clamp(target,0,maximum);
    active=destination!=start;
    duration=ms*1000;
    began=esp_timer_get_time();
}
inline void step(int rows) {
    dragging=false;startTrace();
    glide(((offset+row/2)/row+rows)*row,260);
}
inline void down() {
    suppressTap=active;active=false;dragging=true;
    speed=0;startTrace();lastMove=began;
}
inline void drag(int dy) {
    if(!dragging) return;
    auto now=esp_timer_get_time();
    auto dt=std::clamp<int64_t>(now-lastMove,5000,100000);
    lastMove=now;
    speed=std::clamp(0.58f*speed+0.42f*dy*1000000.f/dt,-2800.f,2800.f);
    offset=std::clamp(offset+dy,0,maximum);
}
inline void up() {
    dragging=false;
    if(esp_timer_get_time()-lastMove>65000) speed=0;
    int target=std::clamp(offset+int(speed*.135f),0,maximum);
    glide((target+row/2)/row*row,std::min(390,130+std::abs(target-offset)));
}
inline bool tick(uint32_t scan,int shown) {
    auto now=esp_timer_get_time();
    if((scan && scan==lastScan) || (!scan && now-lastFrame<16667)) return false;
    lastFrame=now; lastScan=scan;
    if(active) {
        float f=std::clamp(float(now-began)/duration,0.f,1.f);
        offset=start+int(lroundf((destination-start)*(1-(1-f)*(1-f)*(1-f))));
        if(offset==destination || f>=1.f) {offset=destination;active=false;}
    }
    return offset!=shown;
}
inline void record(int64_t before) {
    auto now=esp_timer_get_time();
    slowest=std::max(slowest,uint32_t(now-before));
    if(!frames) traceStart=before;
    elapsed=now-traceStart;
    frames++;
}
inline int thumb() {return std::max(20,height*height/(height+maximum));}
inline int thumbTop() {return top+(height-thumb())*offset/std::max(1,maximum);}
inline int shown=0;
inline bool ensure() {
    if(!strip) {
        strip=new M5Canvas(&M5.Display);
        strip->setPsram(true);
        strip->setColorDepth(16);
        if(!strip->createSprite(ui::W,slots*row)) {delete strip;strip=nullptr;return false;}
    }
    return true;
}
} // namespace wifiList
