#pragma once
#include "curve.hpp"
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>
#include "esp_timer.h"
#include "esp_cache.h"
#include <atomic>

namespace motion {
using namespace ui;
// Bind to the same IDF panel which M5GFX created. A pointer-to-member
// permits access to the protected handle without a downcast to DsiAccess.
struct DsiAccess : lgfx::Panel_DSI {
    static esp_lcd_panel_handle_t handle(lgfx::Panel_DSI &p) {
        return p.*(&DsiAccess::_disp_panel_handle);
    }
};
inline uint16_t *fb=nullptr;
inline int rotation=0;
inline TaskHandle_t worker=nullptr;
inline QueueHandle_t frames=nullptr;
inline SemaphoreHandle_t gate=nullptr;
inline volatile uint32_t scans=0;
inline std::atomic<uint32_t> painted{0}, graphs{0}, worst{0};
// DSI now also calls us while flash is being erased. Keep the scanout path
// in internal memory and don't schedule the PSRAM animation task during OTA.
inline std::atomic<bool> holdAnimation{false};
static_assert(std::atomic<bool>::is_always_lock_free);
static bool IRAM_ATTR onScan(esp_lcd_panel_handle_t,esp_lcd_dpi_panel_event_data_t*,void*) {
    scans=scans+1;
    if(holdAnimation.load(std::memory_order_relaxed)) return false;
    BaseType_t wake=pdFALSE;
    vTaskNotifyGiveFromISR(worker,&wake);
    return wake==pdTRUE;
}
struct State {
    History samples;
    int64_t sampledAt=0;
    bool overview=false, live=false, reset=false;
};
inline int offset(int x,int y) {
    return rotation==1 ? x*H+H-1-y : (W-1-x)*H+y;
}
inline uint16_t native(Color c) { return __builtin_bswap16(pixel(c)); }
inline void flush(int x,int w) {
    int first=rotation==1?x:W-x-w;
    esp_cache_msync(fb+first*H,w*H*sizeof(uint16_t),
        ESP_CACHE_MSYNC_FLAG_DIR_C2M|ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

// A landscape column is contiguous in the portrait display memory.
// Each task iteration writes only changed columns, with no full-screen copy.
inline void column(int x,int y,int count,uint16_t *pixels) {
    if(rotation==1) std::reverse(pixels,pixels+count);
    auto dest=fb+offset(x,rotation==1?y+count-1:y);
    if(uintptr_t(dest)&2) { *dest++=*pixels++; --count; }
    while(count>=2) {
        uint32_t pair=uint32_t(pixels[0])|(uint32_t(pixels[1])<<16);
        memcpy(dest,&pair,4);
        dest+=2; pixels+=2; count-=2;
    }
    if(count) *dest=*pixels;
}

struct Trace {
    int x,y,w,h;
    Color color;
    int previous[440]{};
    float maximum=1,oldMax=1,expired=-1;
    curve::Path path{};
    curve::Paint paint{};
    void update(const std::array<float,60> &samples,float oldest,bool reset) {
        oldMax=maximum;
        maximum=h==90?100.f:std::max(1.f,*std::max_element(samples.begin(),samples.end()));
        expired=oldest;
        path.prepare(samples,expired);
        if(reset) {
            oldMax=maximum;
            paint.init(h,color,true);
            std::fill_n(previous,440,curve::gap-1);
        }
    }
    void draw(const std::array<float,60> &samples,float phase,float pulse) {
        int pos[440];
        const float scale=16.f*h/(maximum*phase+oldMax*(1-phase));
        path.sample(pos,w,h,samples,expired,scale,phase);
        uint16_t pixels[128];
        int first=w+10,end=-10;
        for(int i=0;i<=w+8;i++) {
            int left=std::max(0,i-2),right=std::min(w,i+2);
            if(i<w-8 && std::equal(pos+left,pos+right+1,previous+left)) continue;
            first=std::min(i,first); end=i;
            paint.draw(pixels,i,w,h,pos,5.4f+2.3f*pulse);
            // The grid and gradient stay in place outside the two footprints.
            // At gaps and at the moving endpoint refresh the full column.
            int start=0,count=h+17;
            if(i<w-8) {
                int lo=16*h,hi=0;
                for(int j=left;j<=right;j++) {
                    lo=std::min(lo,std::min(pos[j],previous[j]));
                    hi=std::max(hi,std::max(pos[j],previous[j]));
                }
                if(lo>=0) {
                    start=(lo>>4)+6;
                    count=(hi>>4)+11-start;
                }
            }
            column(x+i,y-8+start,count,pixels+start);
        }
        std::copy_n(pos,w+1,previous);
        if(first<=end) flush(x+first,end-first+1);
    }
};
inline Trace *cpu=nullptr,*rx=nullptr,*tx=nullptr;

inline void logo(float t) {
    uint16_t pixels[52];
    const int amplitude[]={5,11,17,10,5};
    for(int i=0;i<5;i++) {
        float half=3+amplitude[i]*(.76f+.38f*sinf(t*2-i*1.05f));
        for(int dx=0;dx<6;dx++) {
            const int size=int(half)-(dx==0 || dx==5?1:0);
            std::fill_n(pixels,52,native(bg));
            std::fill_n(pixels+26-size,size*2,native(mint));
            column(28+i*9+dx,20,52,pixels);
        }
    }
    flush(28,42);
}
inline void animate(void *) {
    State current,next;
    bool init=false;
    int64_t period=1000000;
    for(;;) {
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        if(xSemaphoreTake(gate,0)!=pdTRUE) continue;
        auto now=esp_timer_get_time();
        if(xQueueReceive(frames,&next,0)) {
            bool reset=next.reset || !init || !current.overview;
            if(next.overview) {
                cpu->update(next.samples.load,current.samples.load.front(),reset);
                rx->update(next.samples.rx,current.samples.rx.front(),reset);
                tx->update(next.samples.tx,current.samples.tx.front(),reset);
            }
            period=reset?0:std::clamp<int64_t>(next.sampledAt-current.sampledAt,250000,1100000);
            current=next;
            init=true;
        }
        if(init && current.live && now-current.sampledAt<5000000) {
            float t=(now%2000000)*.00000314159265f;
            logo(t);
            if(current.overview) {
                float p=period?std::clamp(float(now-current.sampledAt)/period,0.f,1.f):1.f;
                float glow=.5f+.5f*sinf(t*2);
                cpu->draw(current.samples.load,p,glow);
                rx->draw(current.samples.rx,p,glow);
                tx->draw(current.samples.tx,p,glow);
                graphs++;
            }
            painted++;
            uint32_t cost=esp_timer_get_time()-now;
            if(cost>worst.load()) worst=cost;
        }
        xSemaphoreGive(gate);
    }
}
inline void init() {
    curve::lut=new curve::Coverage;
    curve::lut->init();
    cpu=new Trace{50,257,438,90,mint};
    rx=new Trace{238,473,250,62,blue};
    tx=new Trace{238,584,250,62,mint};
    auto base=M5.Display.panel();
    if (!base || M5.getBoard()!=m5::board_t::board_M5Tab5) return;
    auto panel=static_cast<lgfx::Panel_DSI *>(base);
    rotation=(M5.Display.getRotation()+base->config().offset_rotation)&3;
    fb=static_cast<uint16_t *>(panel->config_detail().buffer);
    if(!fb || !(rotation&1) || base->config().panel_width!=H || base->config().panel_height!=W) return;
    frames=xQueueCreate(1,sizeof(State));
    gate=xSemaphoreCreateMutex();
    if(!gate || !frames) return;
    if(xTaskCreatePinnedToCore(animate,"pulse-draw",12288,nullptr,4,&worker,1)!=pdPASS) return;
    esp_lcd_dpi_panel_event_callbacks_t cb{};
    cb.on_refresh_done=onScan;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(DsiAccess::handle(*panel),&cb,nullptr));
}
inline void pause() { if(gate) xSemaphoreTake(gate,portMAX_DELAY); }
inline void resume(const History &data,bool overview,bool live,bool reset) {
    if(worker) {
        State state{data,esp_timer_get_time(),overview,live,reset};
        xQueueOverwrite(frames,&state);
    }
    if(gate) xSemaphoreGive(gate);
}
inline string report() {
    return fmt("us=%lld scans=%u frames=%u graphs=%u max_us=%u",esp_timer_get_time(),
        unsigned(scans),unsigned(painted.load()),unsigned(graphs.load()),unsigned(worst.exchange(0)));
}
} // namespace motion
