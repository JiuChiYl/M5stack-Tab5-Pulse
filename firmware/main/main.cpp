#include "dashboard.hpp"
#include "scroll_benchmark.hpp"
#include "motion.hpp"
#include "preferences.hpp"
#include "updates.hpp"
#include "driver/usb_serial_jtag.h"
#include "esp_system.h"

namespace {
Snapshot data;
Connection linkState;
int64_t lastUsb = -10000, lastWifi = -10000, lastPacket = -10000;
bool redraw = true, capture = false, pageProbe=false;
int ack = -1;
char *serialLine, *httpLine;
size_t used = 0;
bool discard = false;
enum class Gesture { Tap, Down, Move, Up };
struct Tap { int x,y,scroll=0; Gesture kind=Gesture::Tap; };
QueueHandle_t taps;
struct Battery { int level,mv; bool charging; };
QueueHandle_t batteryReadings;

// Keep short taps while the other core is painting the display.
void readTouch(void *) {
    int64_t nextBattery=0;
    bool dragging=false,moved=false;
    int startX=0,startY=0,anchor=0;
    for(;;) {
        M5.update();
        pulseClock::serviceRtc();
        const auto touch=M5.Touch.getDetail();
        if(touch.wasPressed()) {
            startX=touch.x;startY=anchor=touch.y;
            dragging=setup::scrollable && startY>=186 && startY<600;
            moved=false;
            Tap tap{touch.x,touch.y,0,dragging?Gesture::Down:Gesture::Tap};
            xQueueSend(taps,&tap,0);
        }
        if(dragging && touch.isPressed() && abs(anchor-touch.y)>=(moved?1:7)) {
            Tap swipe{startX,startY,anchor-touch.y,Gesture::Move};
            if(xQueueSend(taps,&swipe,0)) {anchor=touch.y;moved=true;}
        }
        if(dragging && touch.wasReleased()) {
            Tap release{startX,startY,0,!moved && abs(touch.y-startY)<18?Gesture::Tap:Gesture::Up};
            xQueueSend(taps,&release,pdMS_TO_TICKS(16));
            dragging=false;
        }
        if(net::ms()>=nextBattery) {
            const int mv=M5.Power.getBatteryVoltage();
            Battery reading{mv>0?int(M5.Power.getBatteryLevel()):-1,mv,M5.Power.isCharging()};
            xQueueOverwrite(batteryReadings,&reading);
            nextBattery=net::ms()+5000;
        }
        vTaskDelay(pdMS_TO_TICKS(8));
    }
}

void reply(const string &message) {
    usb_serial_jtag_write_bytes(message.data(),message.size(),pdMS_TO_TICKS(50));
}

// USB diagnostic readback. Runs only on an explicit USB request, with no
// access to stored credentials. Each run is [length LE16, RGB565 BE16].
void sendScreen() {
    auto pixels = static_cast<const uint16_t *>(ui::screen->getBuffer());
    uint16_t out[1024];
    int n=0;
    reply("PULSE SCREEN 1280 720\n");
    for(int p=0;p<ui::W*ui::H;) {
        int first=p++;
        while(p<ui::W*ui::H && p-first<65535 && pixels[p]==pixels[first]) p++;
        out[n++]=p-first;
        out[n++]=pixels[first];
        if(n==1024 || p==ui::W*ui::H) {
            if(usb_serial_jtag_write_bytes(out,n*2,pdMS_TO_TICKS(500))!=n*2) return;
            n=0;
        }
    }
    reply("\nPULSE END\n");
}

void process(const char *line, bool usb) {
    cJSON *root=cJSON_ParseWithOpts(line,nullptr,true);
    if(!root) return;
    auto cmd=str(root,"cmd");
    if(usb && cmd=="check-releases") {
        const string repo=github::repository(str(root,"repo"));
        int page=number(root,"page",10000);
        if(repo.empty() || !fw::run(fw::Action::Probe,{},std::max(1,page),repo.c_str()))
            reply("PULSE CATALOG BUSY_OR_INVALID\n");
    } else if(usb && cmd.starts_with("fw-")) {
        reply("PULSE FW "+fw::usb(cmd,root)+"\n");
        if(cmd=="fw-begin" && fw::action==fw::Action::USB) {
            setup::open(setup::Page::Files,ui::page<4?ui::page:3);
            setup::forceOpen=true;
        }
    } else if(usb && cmd=="bench-scroll") {
        reply("PULSE SCROLL "+benchmarkScroll()+"\n");
        redraw=true;
    } else if(usb && cmd=="stats") {
        reply("PULSE STATS "+motion::report()+"\n");
        reply(ui::fmt("PULSE LIST y=%d max=%d frames=%u us=%u max_us=%u\n",wifiList::shown,wifiList::maximum,
            unsigned(wifiList::frames),unsigned(wifiList::elapsed),unsigned(wifiList::slowest)));
        reply(ui::fmt("PULSE DEVICE version=%s ssids=%d clock=%d files=%u\n",esp_app_get_description()->version,
            net::found.count,int(pulseClock::ready()),unsigned(fw::local.size())));
        reply(ui::fmt("PULSE TIME source=%d utc=%lld offset=%d rtc_write_error=%d\n",
            int(pulseClock::source.load()),(long long)time(nullptr),pulseClock::zone,int(pulseClock::rtcFailed.load())));
        reply(ui::fmt("PULSE RADIO step=%d err=%d reason=%d http=%d heap=%u tf=%d\n",
            net::stage.load(),net::error.load(),net::reason.load(),net::response.load(),
            unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),int(prefs::fileLoaded)));
    } else if(usb && cmd=="tap") {
        int x=number(root,"x",ui::W-1),y=number(root,"y",ui::H-1);
        if(x>=0 && y>=0 && ui::touch(x,y,data,false)) redraw=true;
    } else if(usb && (cmd=="screen" || cmd=="page")) {
        if(ui::page==4 && (setup::locked() || (setup::keyboard() && setup::peek))) {
            reply("PULSE PRIVATE\n");cJSON_Delete(root);return;
        }
        capture=cmd=="screen";
        int page=number(root,"page",3);
        if(page>=0 && !(ui::page==4 && setup::dialog())) ui::touch(448+125*page,45,data,false);
        redraw=true; pageProbe=!capture;
    } else if(cmd.empty()) {
        Snapshot next;
        if(decode(root,next)) {
            const int64_t now=net::ms();
            if(usb && prefs::current.wifiFirst && now-lastWifi<3200) {
                reply(ui::fmt("PULSE ACK %d standby=1\n",next.seq));
                cJSON_Delete(root);
                return;
            }
            if(usb) { lastUsb=now; ack=next.seq; }
            else lastWifi=now;
            ui::record(next,now-lastPacket>5000);
            lastPacket=now;
            data=std::move(next);
            redraw=true;
        }
    }
    cJSON_Delete(root);
}

void receiveUsb() {
    char chunk[1024];
    for(int pass=0;pass<24;pass++) {
        int n=usb_serial_jtag_read_bytes(chunk,sizeof(chunk),0);
        if(n<=0) return;
        for(int i=0;i<n;i++) {
            char c=chunk[i];
            if(c=='\n') {
                serialLine[used]=0;
                if(!discard && used) process(serialLine,true);
                used=0;
                discard=false;
            } else if(c!='\r') {
                if(c==0 || used>=net::maxFrame) discard=true;
                else if(!discard) serialLine[used++]=c;
            }
        }
    }
}
} // namespace

extern "C" void app_main() {
    auto cfg=M5.config();
    cfg.internal_imu=false;
    cfg.internal_mic=false;
    cfg.internal_spk=false;
    cfg.internal_rtc=true;
    M5.begin(cfg);
    if(M5.Display.width()<M5.Display.height()) M5.Display.setRotation(1);
    net::load();
    // WLAN_PWR_EN is E2.P0 on Tab5. Start from a known C6 power state
    // even if the P4 resets without removing the battery.
    auto &radioPower=M5.getIOExpander(1);
    radioPower.digitalWrite(0,false);
    prefs::load();
    {
        vTaskDelay(pdMS_TO_TICKS(120));
        radioPower.digitalWrite(0,true);
        vTaskDelay(pdMS_TO_TICKS(160));
    }
    ui::applyStyle();
    prefs::start();
    ui::initViews();
    motion::init();
    usb_serial_jtag_driver_config_t serial{};
    serial.rx_buffer_size=32768;
    serial.tx_buffer_size=8192;
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&serial));
    serialLine=static_cast<char *>(heap_caps_malloc(net::maxFrame+1,MALLOC_CAP_SPIRAM));
    httpLine=static_cast<char *>(heap_caps_malloc(net::maxFrame+1,MALLOC_CAP_SPIRAM));
    if(!serialLine || !httpLine) abort();
    linkState.configured=net::config.ssid[0];
    linkState.endpoint=net::config.url;
    net::start();
    fw::start();
    taps=xQueueCreate(32,sizeof(Tap));
    ui::touchQueue=taps;
    batteryReadings=xQueueCreate(1,sizeof(Battery));
    xTaskCreatePinnedToCore(readTouch,"pulse-touch",6144,nullptr,3,nullptr,1);
    ui::splash();
    int64_t nextTick=0,nextProgress=0;
    time_t displayedSecond=-1;
    bool wifiWasUp=false,hadTime=false;
    uint32_t observedSync=0;
    esp_ota_img_states_t state;
    bool pendingValidation=esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)==ESP_OK &&
                           state==ESP_OTA_IMG_PENDING_VERIFY;
    while(true) {
        receiveUsb();
        int64_t now=net::ms();
        net::usbActive=!prefs::current.wifiFirst && now-lastUsb<3200;
        if(xQueueReceive(net::incoming,httpLine,0) && !net::usbActive.load()) process(httpLine,false);
        Battery cell;
        if(xQueueReceive(batteryReadings,&cell,0)) {
            ui::voltage=cell.mv;
            if(cell.level!=ui::battery || cell.charging!=ui::charging) { redraw=true; ++ui::revision; }
            ui::battery=cell.level;
            ui::charging=cell.charging;
        }
        Tap tap;
        static int distance=0;
        while(xQueueReceive(taps,&tap,0)) {
            bool list=ui::page==4 && setup::list();
            bool wireless=list && setup::view==setup::Page::Wireless;
            bool feedGesture=list && setup::view==setup::Page::Releases && tap.x>=430;
            if(tap.kind==Gesture::Down) {
                distance=0;
                if(wireless) wifiList::down();
                if(feedGesture) feed::begin();
            } else if(tap.kind==Gesture::Move) {
                if(wireless) wifiList::drag(tap.scroll);
                else if(feedGesture) feed::drag(tap.scroll);
                else if(list && setup::view!=setup::Page::Releases) {
                    distance+=tap.scroll;
                    int unit=setup::view==setup::Page::Notes?32:70;
                    if(abs(distance)>=unit) {setup::scroll(distance/unit);distance%=unit;}
                }
            } else if(tap.kind==Gesture::Up) {
                if(wireless) wifiList::up();
                if(feedGesture) feed::releaseDrag();
            } else {
                if(wireless && wifiList::dragging) {
                    wifiList::dragging=false;
                    if(wifiList::suppressTap) {wifiList::up();continue;}
                }
                if(feedGesture && feed::held) {
                    feed::held=false;
                    if(feed::stopOnly) {feed::releaseDrag();continue;}
                }
                if(ui::touch(tap.x,tap.y,data)) redraw=true;
            }
        }
        if(net::receiveScan() && setup::view==setup::Page::Wireless) {
            wifiList::reset(net::found.count);setup::first=0;setup::dirty=true;
        }
        if(fw::action==fw::Action::USB && now-fw::heartbeat>20000) {fw::abortUSB();reply("PULSE FW TIMEOUT\n");}
        if(auto result=fw::receive()) {
            if(result->action==fw::Action::List || result->action==fw::Action::Check) {
                ++ui::revision;redraw=true;
            }
            if(result->action==fw::Action::Verify)
                reply(result->error==fw::Error::Ok?"PULSE FW READY\n":"PULSE FW REJECTED\n");
            if(result->action==fw::Action::Install && result->error==fw::Error::Ok) {
                ui::installStrip(100);
                vTaskDelay(pdMS_TO_TICKS(250));esp_restart();
            }
            if(result->action==fw::Action::Probe) {
                reply(ui::fmt("PULSE CATALOG error=%d count=%u next=%d\n",int(result->error),
                     unsigned(result->items.size()),int(result->more)));
            } else setup::completed(*result);
            delete result;
        }
        if(setup::forceOpen) {
            if(ui::page!=4) setup::parent=ui::page;
            // The setup canvas is the last view after the Connect tab was removed.
            static_assert(std::size(ui::views)==5);
            ui::page=4;setup::forceOpen=false;redraw=true;
        }
        bool wifiUp=net::address.load()!=0;
        if(wifiUp!=wifiWasUp) {
            ++ui::revision;redraw=true;
            if(ui::page==4 && setup::view==setup::Page::Releases && wifiUp && *net::extra.repo && fw::action==fw::Action::Idle)
                setup::request(1);
            wifiList::invalidate();
            setup::dirty=true;wifiWasUp=wifiUp;
        }
        if(ui::page==4 && fw::action!=fw::Action::Idle && now>=nextProgress) {
            int progress=fw::percent.load();
            if(progress!=setup::lastPercent) {
                if(fw::action!=fw::Action::Install) setup::lastPercent=progress;
                setup::dirty=true;
            }
            nextProgress=now+300;
        }
        auto synced=pulseClock::syncCount.load();
        if(synced!=observedSync) {
            // A valid-looking but stale RTC can fail TLS before the first
            // network fix. Don't leave an automatic retry stuck for 15 min.
            if(!observedSync && fw::releases.empty()) fw::nextCheck=0;
            observedSync=synced;
            if(ui::page==4) setup::dirty=true;
        }
        bool haveTime=pulseClock::ready();
        if(haveTime!=hadTime) {
            hadTime=haveTime;
            if(ui::page==4) setup::dirty=true;
        }
        setup::autoLoad(ui::page==4);
        bool catalog=ui::page==4 && setup::view==setup::Page::Releases;
        if(catalog && !setup::dirty && !capture) ui::scrollFeed();
        bool wireless=ui::page==4 && setup::view==setup::Page::Wireless;
        if(!wireless && wifiList::banks) wifiList::release();
        if(wireless && !setup::dirty && !capture) ui::scrollWifi();
        if(ui::page==4 && setup::dirty) redraw=true;
        if(prefs::commit()) { ++ui::revision; ++ui::settingsRev; if(ui::page==3) redraw=true; }
        now=net::ms();
        bool clockPage=ui::page==4 && setup::view==setup::Page::Clock;
        if(linkState.online!=(now-lastPacket<5000) || (ui::page==4 && (setup::view==setup::Page::Network || clockPage) && now>=nextTick)) redraw=true;
        time_t second=haveTime?time(nullptr):0;
        if(second!=displayedSecond && !setup::locked() && !capture && !redraw &&
           !(wireless && (wifiList::dragging || wifiList::active)) && !(catalog && (feed::held || feed::moving))) {
            ui::tickClock();
            displayedSecond=second;
        }
        if(redraw) {
            linkState.age=(now-lastPacket)/1000;
            linkState.online=now-lastPacket<5000;
            linkState.usb=linkState.online && lastUsb==lastPacket;
            esp_ip4_addr_t ip{net::address.load()};
            linkState.wifi=ip.addr!=0;
            linkState.ip=ip.addr?ui::fmt(IPSTR, IP2STR(&ip)):"";
            linkState.http=net::response;
            linkState.endpoint=net::config.url;
            linkState.configured=net::config.ssid[0];
            linkState.step=net::stage;
            linkState.err=net::error;
            linkState.reason=net::reason;
            if(ui::page!=4 || setup::dirty || capture || pageProbe || (now>=nextTick && !(wireless && (wifiList::dragging || wifiList::active)) && !(catalog && (feed::held || feed::moving)))) {
                setup::dirty=false;
                ui::render(data,linkState,capture);
                displayedSecond=second;
                if(fw::action==fw::Action::Install && !fw::installVisible) {
                    setup::lastPercent=0;
                    fw::installVisible=true;
                }
                nextTick=now+1000;
            }
            if(pageProbe) {
                reply(ui::fmt("PULSE PAGE %d ms=%d cached=%d blends=%d mix_ms=%d\n",ui::page,int(net::ms()-now),int(ui::hit),ui::blends,ui::blendMs));
                pageProbe=false;
            }
            redraw=ui::refreshSoon;
            if(ack>=0) {
                reply(ui::fmt("PULSE TF mount=%d MB=%u config=%d protected=%d\n",int(prefs::mountResult),
                    unsigned(prefs::cardBytes/1000000),int(prefs::fileLoaded),int(prefs::protectedFile)));
                reply("PULSE STATS "+motion::report()+"\n");
                reply(ui::fmt("PULSE ACK %d %dx%d touch=%d page=%d nvs=%d ms=%d ppa=%d bat=%d mv=%d chg=%d\n",ack,
                    int(M5.Display.width()),int(M5.Display.height()),int(M5.Touch.isEnabled()),ui::page,
                    int(net::storage),int(net::ms()-now),int(ui::accelerated),ui::battery,ui::voltage,int(ui::charging)));
                ack=-1;
            }
        } else if(!capture) ui::warm(data,linkState);
        if(capture) {
            if(ui::page!=4 || !setup::peek) sendScreen();
            else reply("PULSE PRIVATE\n");
            capture=false;
        }
        if(pendingValidation && now>=10000 && ui::screen && M5.Touch.isEnabled() && motion::scans>30 &&
           net::storage && fw::jobs && net::stage>=11 && net::response!=-2) {
            if(esp_ota_mark_app_valid_cancel_rollback()==ESP_OK) pendingValidation=false;
        }
        if(pendingValidation && now>=30000) esp_ota_mark_app_invalid_rollback_and_reboot();
        vTaskDelay(pdMS_TO_TICKS((wireless || catalog)?1:4));
    }
}
