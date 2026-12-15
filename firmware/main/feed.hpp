#pragma once
#include "graphics.hpp"
#include "release.hpp"
#include "esp_timer.h"

// A viewport over the concatenated GitHub pages. Absolute pixel offsets keep
// the same release under the finger while another page arrives.
namespace feed {
constexpr int left=436,top=190,width=784,row=100,visible=4,height=400,slots=6;
inline int offset=0,shown=0,limit=0,start=0,end=0;
inline int64_t since=0,lastMove=0,frameAt=0;
inline float velocity=0;
inline bool held=false,moving=false,stopOnly=false,blocked=false;
inline int keys[slots]{};
inline M5Canvas *cache=nullptr;
inline void invalidate() {std::fill_n(keys,slots,-1);}
inline void setCount(int count) {
    limit=release::lastOffset(count)*row;
    offset=std::min(offset,limit);shown=std::min(shown,limit);
    end=std::min(end,limit);
    invalidate();
}
inline void jump(int index) {
    offset=shown=std::clamp(index*row,0,limit);
    since=lastMove=frameAt=0;
    held=moving=stopOnly=false;velocity=0;
    invalidate();
}
inline bool ready() {
    if(cache) return true;
    cache=new M5Canvas(&M5.Display);
    cache->setPsram(true);
    cache->setColorDepth(16);
    if(cache->createSprite(ui::W,ui::H)) return true;
    delete cache;cache=nullptr;return false;
}
inline void begin() {
    stopOnly=moving;moving=false;held=true;
    velocity=0;offset=shown;lastMove=esp_timer_get_time();
}
inline void drag(int pixels) {
    if(!held) return;
    auto now=esp_timer_get_time();
    auto dt=std::clamp<int64_t>(now-lastMove,8000,100000);
    velocity=std::clamp(.55f*velocity+.45f*pixels*1000000.f/dt,-3500.f,3500.f);
    offset=std::clamp(offset+pixels,0,limit);lastMove=now;
}
inline void releaseDrag() {
    held=false;since=esp_timer_get_time();
    if(since-lastMove>80000) velocity=0;
    start=offset;
    int target=std::clamp(start+int(velocity*.145f),0,limit);
    end=((target+row/2)/row)*row;
    moving=start!=end;
}
inline bool tick() {
    auto now=esp_timer_get_time();
    if(now-frameAt<16500) return false;
    if(moving) {
        float p=std::min(1.f,float(now-since)/(145000+std::abs(end-start)*410));
        offset=start+int(lroundf((end-start)*(1-(1-p)*(1-p)*(1-p))));
        if(offset==end || p>=1) {offset=end;moving=false;}
    }
    if(offset==shown) return false;
    frameAt=now;
    return true;
}
inline int thumb(){return std::max(24,height*height/(limit+height));}
inline int railY(){return top+(height-thumb())*offset/std::max(1,limit);}
inline int index(int y){return (shown+y-top)/row;}
} // namespace feed
