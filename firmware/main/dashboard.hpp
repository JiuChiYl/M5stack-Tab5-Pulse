#pragma once
#include "graphics.hpp"
#include "motion.hpp"
#include "setup.hpp"
#include "driver/ppa.h"
#include "esp_timer.h"
#include <lgfx/v1/platforms/esp32p4/Panel_DSI.hpp>

namespace ui {
inline History history;
inline int page = 0, group = 0;
inline int &brightness=prefs::current.brightness;
inline bool styleChanged=true,themeChanged=false,intro=false;
inline bool showUpdate() {
    return fw::hasUpdate() && (page!=4 || (!setup::dialog() && !setup::keyboard()));
}
inline void applyStyle() {
    motion::pause();
    colors=palettes[prefs::current.theme];
    if(motion::cpu) {
        motion::cpu->color=motion::tx->color=mint;
        motion::rx->color=blue;
    }
    motion::resume(history,false,false,true);
    M5.Display.setBrightness(brightness);
    styleChanged=true;
}
inline string host;
inline uint32_t revision=0,settingsRev=0,hostRev=0;
inline QueueHandle_t touchQueue=nullptr;
inline bool refreshSoon=false;
inline void record(const Snapshot &s, bool reset) {
    ++revision;
    if (s.host != host || reset) { history = History(); ++hostRev; }
    host = s.host;
    history.append(s);
}
inline string metric(float value, int precision = 0) {
    return value < 0 ? "--" : fmt("%.*f", precision, value);
}
inline string watts(float value) { return value < 0 ? "--" : metric(value, value < 100) + " W"; }
inline string memory(float used, float total) {
    return used < 0 || total <= 0 ? "--" : fmt("%.1f / %.1f GiB",used/1024,total/1024);
}
inline string state(const Model &m) {
    if(m.state=="running") return L("Running","推理中");
    if(m.state=="idle") return L("Idle","待命");
    if(m.state=="loaded") return L("Loaded","已加载");
    return L("Available","已提供");
}
inline int battery=-1,voltage=0;
inline bool charging=false;
inline void tabs() {
    const char *tabs[] = {L("Overview","总览"),L("GPU","算力卡"),L("Models","AI 模型"),L("Settings","设置")};
    const Color active=mix(panel,mint,39);
    box(384,15,504,60,panel,18);
    for(int i=0;i<4;i++) {
        const bool selected=std::min(page,3)==i;
        if(selected) box(390+i*125,21,117,48,active,13);
        text(448+i*125,45,tabs[i],prefs::current.chinese?22:18,selected?mint:sub,113,Center,selected?active:panel);
    }
}
inline void drawClock() {
    if(showUpdate()) text(1191,45,setup::clockText(true),18,white,61,Right,bg);
    else text(1252,45,setup::clockText(),22,white,110,Right,bg);
}
inline void header(const Snapshot &s, const Connection &link) {
    const int bars[] = {12,28,42,24,14};
    for (int i=0;i<5;i++) box(28+i*9,46-bars[i]/2,6,bars[i],mint,3);
    text(85,44,"Pulse",36,white,128,Left,bg);
    screen->drawFastVLine(202,30,32,track);
    text(218,45,s.host.empty()?"Tab5":s.host,18,sub,156,Left,bg);
    tabs();
    Color status = link.online ? mint : gold;
    screen->fillCircle(918,45,5,status);
    // An amber Wi-Fi label means internet access may be available even
    // while the separate monitoring server is offline.
    text(933,45,link.online && link.usb?"USB":link.wifi?"Wi-Fi":L("Offline","离线"),
         link.online || link.wifi?22:18,status,78,Left,bg);
    Color cell=charging?mint:battery<0?faint:battery<=15?pink:battery<30?gold:white;
    for(int i=0;i<2;i++) screen->drawRoundRect(1015+i,34+i,42-2*i,22-2*i,5,cell);
    box(1059,41,3,8,cell,1);
    if(battery>0) box(1019,38,std::max(2,34*battery/100),14,cell,1);
    if(charging) {
        screen->fillTriangle(1038,35,1029,46,1037,46,bg);
        screen->fillTriangle(1034,55,1043,44,1035,44,bg);
    }
    text(1070,45,battery<0?"--":fmt("%d%%",battery),22,cell,68,Left,bg);
    drawClock();
    if(showUpdate()) {
        Color tint=mix(bg,mint,42);
        box(1205,18,56,54,tint,16);
        box(1231,29,4,19,mint,2);
        screen->fillTriangle(1223,43,1242,43,1233,53,mint);
        box(1221,57,24,3,mint,1);
        screen->fillCircle(1254,22,7,gold);
    }
}
inline bool updating=false,liveSurface=false;
inline void processor(const Snapshot &s) {
    if(updating) fillArea(45,153,260,91,panel);
    else {
        box(24,92,492,284);
        title(24,92,Chip,mint,L("Processor","处理器"));
        badge(492,130,fmt(L("%d threads","%d 线程"),s.threads),mint);
    }
    const string load = metric(s.cpu);
    text(47,199,load,68);
    text(56+width(load,68),211,"%",28,mint);
    if(updating) return;
    text(492,206,L("60 samples","最近 60 次"),18,sub,160,Right);
    if(!liveSurface) graph(50,257,438,90,history.load,100,mint);
}
inline void ram(const Snapshot &s) {
    box(532,92,360,284);
    title(532,92,Memory,violet,L("Memory","内存"));
    float pct = s.total > 0 && s.used>=0 ? s.used * 100 / s.total : -1;
    constexpr int cx=712,cy=245,r=92;
    screen->fillArc(cx,cy,r,r-13,145,395,track);
    if(pct>0) screen->fillArc(cx,cy,r,r-13,145,145+2.5f*std::min(100.f,pct),violet);
    text(cx,235,metric(pct)+"%",36,white,150,Center);
    text(cx,275,L("Used","已使用"),18,sub,128,Center);
    text(cx,337,memory(s.used,s.total),22,white,315,Center);
}
inline void power(const Snapshot &s) {
    box(908,92,348,284);
    title(908,92,Bolt,gold,L("Power","功耗"));
    float gpu=s.gpuPower();
    float value=s.systemW>=0?s.systemW:s.cpuW>=0?s.cpuW:gpu;
    badge(1232,130,s.systemW>=0?L("System","整机"):s.cpuW>=0?L("CPU package","CPU 封装"):gpu>=0?L("GPU","算力卡"):L("No sensor","暂无读数"),gold);
    string valueText = metric(value,value>=0 && value<100);
    text(932,203,valueText,52,white,224);
    text(std::min(1180,943+width(valueText,52)),211,"W",28,gold);
    screen->drawFastHLine(932,251,300,stroke);
    text(932,287,L("CPU package","CPU 封装"),18,sub);
    text(1230,287,watts(s.cpuW),22,white,160,Right);
    text(932,334,L("GPU total","算力卡合计"),18,sub);
    text(1230,334,watts(gpu),22,white,160,Right);
}
inline void traffic(const Snapshot &s) {
    if(!updating) {
        box(24,392,492,304);
        title(24,392,Traffic,blue,L("Network","网络吞吐"));
        text(491,430,s.iface=="ALL"?L("All adapters","全部网卡"):s.iface,18,sub,240,Right);
    }
    for(int i=0;i<2;i++) {
        int y=501+111*i;
        Color c=i?mint:blue;
        if(updating) fillArea(44,y-3,180,48,panel);
        else text(50,y-23,i?L("Upload","上传"):L("Download","下载"),18,c);
        const auto &data=i?history.tx:history.rx;
        float rate=data.back();
        const char *units[]={"B/s","KiB/s","MiB/s","GiB/s","TiB/s"};
        int unit=0;
        while(rate>=1024 && unit<4) { rate/=1024; unit++; }
        string value=metric(rate,rate>=100 || unit==0?0:1);
        text(48,y+20,value,36,white,110);
        text(57+width(value,36),y+26,units[unit],18,sub);
        if(!updating && !liveSurface) graph(238,y-28,250,62,data,std::max(1.f,*std::max_element(data.begin(),data.end())),c);
    }
    if(!updating) screen->drawFastHLine(48,556,444,stroke);
}
inline void empty(int cx, int cy, bool gpu, bool unavailable) {
    Color accent=gpu?blue:violet;
    for(int row=-2;row<=2;row++) for (int col=-6;col<=6;col++) {
        if(abs(col)>2) screen->fillCircle(cx+col*16,cy+row*14,2,track);
    }
    screen->fillCircle(cx,cy,39,mix(panel,accent,22));
    screen->drawCircle(cx,cy,38,mix(panel,accent,55));
    icon(cx,cy,gpu?Gpu:Layers,accent);
    text(cx,cy+82,gpu?(unavailable?L("No GPU data","未读到算力卡"):L("No GPUs","暂无算力卡")):(unavailable?L("Service offline","模型服务未连接"):L("No loaded models","暂无已加载模型")),22,white,310,Center);
    text(cx,cy+123,gpu?"NVIDIA  /  AMD":"Ollama  /  vLLM",18,sub,300,Center);
}
inline void compute(const Snapshot &s) {
    box(532,392,360,304);
    title(532,392,Gpu,blue,L("GPU","算力卡"));
    if(s.cards.empty()) empty(712,516,true,s.gpuCount<0);
    else {
        const auto &card=*std::max_element(s.cards.begin(),s.cards.end(),
            [](auto &a,auto &b){return a.util < b.util;});
        badge(868,430,fmt(L(s.gpuCount==1?"%d GPU":"%d GPUs","%d 张"),s.gpuCount),blue);
        text(558,489,fmt("#%d  ",card.id)+card.name,22,white,309);
        text(558,546,metric(card.util)+"%",36);
        text(866,548,metric(card.temp)+" °C",22,sub,142,Right);
        bar(558,581,308,card.util,blue);
        text(558,639,L("VRAM","显存"),18,sub);
        text(866,639,memory(card.used,card.total),18,white,250,Right);
    }
    box(908,392,348,304);
    title(908,392,Layers,violet,L("Models","AI 模型"));
    if(s.models.empty()) empty(1082,516,false,s.modelCount<0);
    else {
        badge(1232,430,fmt(L(s.modelCount==1?"%d model":"%d models","%d 个"),s.modelCount),violet);
        for (int i=0;i<std::min(2,int(s.models.size()));i++) {
            auto &m=s.models[i];
            text(932,488+111*i,m.name,22,white,300);
            text(932,530+111*i,m.source,18,sub);
            text(1230,530+111*i,state(m),18,m.state=="running"?mint:violet,170,Right);
            if(!i && s.models.size()>1) screen->drawFastHLine(932,564,300,stroke);
        }
    }
}
inline int groups(const Snapshot &s) {
    if (page==1) return (s.cards.size()+3)/4;
    if (page==2) return (s.models.size()+4)/5;
    return 0;
}
inline void detail(const Snapshot &s) {
    const bool gpu=page==1;
    int total=groups(s);
    group=std::clamp(group,0,std::max(0,total-1));
    int count=gpu?s.gpuCount:s.modelCount;
    box(24,92,1232,604);
    title(32,102,gpu?Gpu:Layers,gpu?blue:violet,gpu?L("GPU details","算力卡详情"):L("AI models","模型服务"));
    if (!total) { empty(640,320,gpu,count<0); return; }
    text(345,140,fmt(L("%d %s","共 %d %s"),count,gpu?L(count==1?"GPU":"GPUs","张"):L(count==1?"model":"models","个")),18,sub);
    if(total>1) {
        box(866,111,122,58,track,15); box(1106,111,122,58,track,15);
        text(927,140,L("Previous","上一页"),22,white,110,Center,track);
        text(1047,140,fmt("%d / %d",group+1,total),22,sub,108,Center);
        text(1167,140,L("Next","下一页"),22,white,110,Center,track);
    }
    screen->drawFastHLine(52,188,1176,stroke);
    if(gpu) {
        for(int i=0;i<4 && 4*group+i<int(s.cards.size());i++) {
            auto &g=s.cards[4*group+i];
            int x=64+(i%2)*606,y=232+(i/2)*240;
            text(x,y,fmt("#%d   ",g.id)+g.name,28,white,545);
            text(x,y+56,L("Utilization","计算占用"),18,sub);
            text(x+536,y+56,metric(g.util)+"%",22,blue,120,Right);
            bar(x,y+82,536,g.util,blue);
            text(x,y+126,L("VRAM","显存"),18,sub);
            text(x+536,y+126,memory(g.used,g.total),22,white,396,Right);
            bar(x,y+150,536,g.total>0?g.used*100/g.total:0,violet);
            text(x,y+194,L("Temp   ","温度   ")+metric(g.temp)+" °C",18,sub);
            text(x+536,y+194,L("Power   ","功耗   ")+watts(g.watts),18,gold,272,Right);
        }
    } else {
        for(int i=0;i<5 && 5*group+i<int(s.models.size());i++) {
            auto &m=s.models[5*group+i];
            int y=239+i*95;
            text(64,y,m.name,22,white,572);
            text(660,y,m.source,22,sub);
            string info=m.requests>=0?metric(m.requests)+L(m.requests==1?" request":" requests"," 个请求"):m.vram>=0?metric(m.vram/1024,1)+L(" GiB VRAM"," GiB 显存"):"";
            text(1030,y,info,22,sub,240,Right);
            badge(1212,y,state(m),m.state=="running"?mint:violet);
            if(i<4) screen->drawFastHLine(60,y+48,1150,stroke);
        }
    }
}
inline void themeTile(int i,int x,int y) {
    const char *names[]={L("Midnight","薄荷夜色"),L("Ocean","深海蓝"),L("Amber","暖琥珀"),L("Daylight","晴昼")};
    const auto &p=palettes[i];
    const bool selected=i==prefs::current.theme;
    box(x,y,262,216,selected?mint:stroke,19);
    box(x+3,y+3,256,210,p.bg,16);
    text(x+19,y+34,names[i],22,p.white,185,Left,p.bg);
    screen->drawCircle(x+226,y+34,11,selected?p.mint:p.faint);
    if(selected) screen->fillCircle(x+226,y+34,7,p.mint);
    box(x+18,y+66,132,90,p.panel,12);
    box(x+158,y+66,86,90,p.panel,12);
    constexpr int heights[]={19,31,26,45,33,29,43,61,50,56,39};
    for(int j=0;j<11;j++)
        box(x+31+10*j,y+143-heights[j],6,heights[j],mix(p.panel,p.mint,110+j*14),3);
    screen->fillArc(x+201,y+111,28,21,-90,270,p.track);
    screen->fillArc(x+201,y+111,28,21,-90,155,p.violet);
    const Color accents[]={p.mint,p.blue,p.violet,p.gold};
    for(int j=0;j<4;j++) box(x+20+57*j,y+179,51,11,accents[j],5);
}
inline void selector(int y,const char *a,const char *b,bool second) {
    box(874,y-33,344,66,bg,18);
    const Color selected=mix(panel,mint,42);
    box(second?1046:880,y-27,166,54,selected,14);
    text(963,y,a,22,second?sub:mint,154,Center,second?bg:selected);
    text(1129,y,b,22,second?mint:sub,154,Center,second?selected:bg);
}
inline void settings() {
    box(24,92,612,604); box(652,92,604,604);
    title(32,104,Layers,mint,L("Theme","界面主题"));
    text(598,142,L("Tap to switch","轻触切换"),18,sub,196,Right);
    for(int i=0;i<4;i++) themeTile(i,58+i%2*282,194+i/2*238);
    title(660,104,Bolt,blue,L("Display & system","显示与连接"));
    text(690,195,L("Brightness","屏幕亮度"),22);
    text(1218,195,fmt("%d%%",brightness*100/255),22,mint,110,Right);
    bar(698,233,508,brightness*100.f/255,mint,14);
    screen->fillCircle(698+508*brightness/255,240,16,white);
    text(690,306,L("Animations","实时动画"),22);
    selector(306,L("Off","关闭"),L("On","开启"),prefs::current.animate);
    text(690,384,L("Prefer","数据来源"),22);
    selector(384,"USB","Wi-Fi",prefs::current.wifiFirst);
    text(690,462,L("Language","语言"),22);
    selector(462,"English","中文",prefs::current.chinese);
    setup::button(689,523,250,63,L("Network","网络"),blue);
    setup::button(953,523,264,63,L("Firmware","系统更新"),mint);
    const bool tf=prefs::card && !prefs::failed && !prefs::protectedFile;
    text(690,639,tf?fmt("TF   %.1f GB",prefs::cardBytes/1.e9):L("Device storage","机内存储"),18,sub);
    if(voltage>0) text(1000,639,fmt("%.2f V",voltage/1000.f),18,charging?mint:sub,125,Center);
    const bool problem=prefs::failed || prefs::protectedFile;
    badge(1218,639,(prefs::pending||prefs::saving)?L("Saving","保存中"):problem?L("Check TF card","请检查 TF 卡"):tf?L("Saved","已保存"):L("Local","本机设置"),problem?gold:mint);
}
inline bool touch(int x,int y,const Snapshot &s,bool physical=true) {
    if(fw::action==fw::Action::Install) return false;
    if(showUpdate() && x>=1198 && y>=9 && y<82) {
        setup::browseUpdates();page=4;group=0;return true;
    }
    if(page==4 && (y>=87 || setup::dialog() || setup::locked())) {
        if(setup::tap(x,y,physical)) {page=setup::parent;setup::scrollable=false;}
        return true;
    }
    if(page==4 && y<87 && x>=386 && x<886) {setup::go(setup::Page::Network);setup::scrollable=false;}
    if(page==3 && x>=683 && x<1224 && y>=516 && y<=591) {
        setup::open(x<948?setup::Page::Network:setup::Page::Releases,3);page=4;return true;
    }
    if(y<87 && x>=386 && x<886) { page=(x-386)/125; group=0; return true; }
    if(page==0 && y>=392 && x>=532) { page=x<900?1:2; group=0; return true; }
    int n=groups(s);
    if(n>1 && y>=96 && y<187 && x>850) {
        if(x<1000) group=(group+n-1)%n;
        if(x>1090) group=(group+1)%n;
        return true;
    }
    if(page==3) {
        auto &p=prefs::current;
        if(x>=58 && x<602 && y>=194 && y<648 && (x-58)%282<262 && (y-194)%238<216) {
            int theme=(x-58)/282+2*((y-194)/238);
            if(p.theme==theme) return false;
            themeChanged=true;
            p.theme=theme;
            applyStyle();
        } else if(x>=674 && x<=1230 && abs(y-240)<=27) {
            brightness=std::clamp((x-698)*255/508,20,255);
            M5.Display.setBrightness(brightness);
        } else if(x>=874 && x<=1218 && abs(y-306)<=36) {
            if(p.animate==(x>=1046)) return false;
            p.animate=x>=1046;
            applyStyle();
        } else if(x>=874 && x<=1218 && abs(y-384)<=36) {
            if(p.wifiFirst==(x>=1046)) return false;
            p.wifiFirst=x>=1046;
        } else if(x>=874 && x<=1218 && abs(y-462)<=36) {
            if(p.chinese==(x>=1046)) return false;
            p.chinese=x>=1046;
            applyStyle();
        } else return false;
    } else return false;
    ++revision;
    ++settingsRev;
    prefs::changed();
    return true;
}
inline bool accelerated = false;
inline bool transfer(ppa_srm_oper_config_t &op) {
    static ppa_client_handle_t handle=nullptr;
    if(!handle) {
        ppa_client_config_t init{};
        init.oper_type=PPA_OPERATION_SRM;
        init.max_pending_trans_num=1;
        if(ppa_register_client(&init,&handle)!=ESP_OK) return false;
    }
    op.in.srm_cm=op.out.srm_cm=PPA_SRM_COLOR_MODE_RGB565;
    op.scale_x=op.scale_y=1.f;
    op.mode=PPA_TRANS_MODE_BLOCKING;
    return ppa_do_scale_rotate_mirror(handle,&op)==ESP_OK;
}
inline bool present(int left=0,int top=0,int width=W,int height=H,void *target=nullptr,int srcY=-1) {
    // The Tab5 DSI panel scans portrait RGB565. Rotate the entire landscape
    // canvas in hardware, including the sprite's byte-order conversion.
    auto panel=M5.Display.panel();
    if (!panel || M5.getBoard()!=m5::board_t::board_M5Tab5) return false;
    const auto &cfg=panel->config();
    int r=(M5.Display.getRotation()+cfg.offset_rotation)&3;
    if (!(r&1) || cfg.panel_width!=H || cfg.panel_height!=W) return false;
    auto fb=target?target:static_cast<lgfx::Panel_DSI *>(panel)->config_detail().buffer;
    if (!fb) return false;
    ppa_srm_oper_config_t op{};
    op.in.buffer=screen->getBuffer();
    op.in.pic_w=W;
    op.in.pic_h=H;
    op.in.block_w=width;
    op.in.block_h=height;
    op.in.block_offset_x=left;
    op.in.block_offset_y=srcY<0?top:srcY;
    op.out.buffer=fb;
    op.out.buffer_size=W*H*2;
    op.out.pic_w=H;
    op.out.pic_h=W;
    op.out.block_offset_x=r==1 ? H-top-height : top;
    op.out.block_offset_y=r==1 ? left : W-left-width;
    op.rotation_angle=r==1?PPA_SRM_ROTATION_ANGLE_270:PPA_SRM_ROTATION_ANGLE_90;
    op.byte_swap=true;
    if(!transfer(op)) return false;
    if(srcY>=0) return true;
    // Check orientation and colors against the physical framebuffer.
    const auto src=static_cast<const uint16_t *>(screen->getBuffer());
    const auto dst=static_cast<const uint16_t *>(fb);
    for(int y=top+12;y<top+height;y+=97) for(int x=left+24;x<left+width;x+=87) {
        int offset=r==1?x*H+H-1-y:(W-1-x)*H+y;
        if(dst[offset]!=__builtin_bswap16(src[y*W+x])) return false;
    }
    return true;
}
// Both frames are in native panel orientation. PPA overlays the new frame
// onto the current one. Opacity is relative to the remaining old pixels.
inline int blends=0,blendMs=0;
inline bool compose(ppa_blend_oper_config_t &op,unsigned alpha) {
    static ppa_client_handle_t blender=nullptr;
    if(!blender) {
        ppa_client_config_t cfg{};
        cfg.oper_type=PPA_OPERATION_BLEND;
        cfg.max_pending_trans_num=1;
        if(ppa_register_client(&cfg,&blender)!=ESP_OK) return false;
    }
    op.in_bg.blend_cm=op.in_fg.blend_cm=op.out.blend_cm=PPA_BLEND_COLOR_MODE_RGB565;
    op.bg_alpha_update_mode=op.fg_alpha_update_mode=PPA_ALPHA_FIX_VALUE;
    op.bg_alpha_fix_val=255;
    op.fg_alpha_fix_val=alpha;
    op.mode=PPA_TRANS_MODE_BLOCKING;
    return ppa_do_blend(blender,&op)==ESP_OK;
}
inline bool crossfade() {
    static void *next=nullptr;
    if(!motion::fb) return false;
    if(!next) next=heap_caps_aligned_alloc(128,W*H*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!next || !present(0,0,W,H,next)) return false;
    ppa_blend_oper_config_t op{};
    op.in_bg.buffer=motion::fb;
    op.in_bg.pic_w=op.in_bg.block_w=op.out.pic_w=H;
    op.in_bg.pic_h=op.in_bg.block_h=op.out.pic_h=W;
    op.in_fg=op.in_bg;
    op.in_fg.buffer=next;
    op.out.buffer=motion::fb;
    op.out.buffer_size=W*H*2;
    auto start=net::ms();
    // Target visible weights for the incoming page: 12, 31, 56, 80, 94, 100%.
    for(unsigned alpha:{31,56,92,139,179,255}) {
        auto frame=net::ms();
        if((touchQueue && uxQueueMessagesWaiting(touchQueue)) || frame-start>106) alpha=255;
        if(!compose(op,alpha)) return false;
        blends++;
        if(alpha==255) break;
        auto wait=17-(net::ms()-frame);
        if(wait>0) vTaskDelay(pdMS_TO_TICKS(wait));
    }
    blendMs=net::ms()-start;
    return true;
}
// Rotate a row only when its contents change. The scan path below then
// reads short consecutive RGB565 runs in native portrait orientation.
inline bool cacheWifi() {
    namespace wl=wifiList;
    if(!wl::banks) {
        int requested=std::clamp((setup::size()+wl::slots-1)/wl::slots,1,wl::maxBanks);
        while(wl::banks<requested && heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>6*1024*1024) {
            auto mem=heap_caps_aligned_alloc(128,W*wl::span*2,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            if(!mem) break;
            wl::nativeStrip[wl::banks++]=mem;
        }
    }
    if(!wl::banks || !wl::strip) return false;
    bool clockwise=motion::rotation==1;
    while(wl::pending) {
        int first=__builtin_ctz(wl::pending),end=first+1;
        const int bank=wl::bank(wl::key[first]);
        while((wl::pending&(1U<<end)) && wl::bank(wl::key[end])==bank) end++;
        ppa_srm_oper_config_t op{};
        op.in.buffer=wl::strip->getBuffer();
        op.in.pic_w=op.in.block_w=W;
        op.in.pic_h=wl::span;
        op.in.block_offset_y=first*wl::row;
        op.in.block_h=(end-first)*wl::row;
        op.out.buffer=wl::nativeStrip[bank];
        op.out.buffer_size=W*wl::span*2;
        op.out.pic_w=wl::span;op.out.pic_h=W;
        op.out.block_offset_x=(clockwise?wl::slots-end:first)*wl::row;
        op.rotation_angle=clockwise?PPA_SRM_ROTATION_ANGLE_270:PPA_SRM_ROTATION_ANGLE_90;
        op.byte_swap=true;
        if(!transfer(op)) return false;
        for(int j=first;j<end;j++) wl::ready[bank*wl::slots+j]=wl::key[j];
        wl::pending&=~((1U<<end)-1);
    }
    return true;
}
// Use gaps between input events to pre-render a single future row.
inline bool warmWifi() {
    namespace wl=wifiList;
    if(!accelerated || !wl::maximum || wl::dragging || wl::active || net::scanning) return false;
    if(wl::pending) return cacheWifi();
    int from=wl::shown/wl::row;
    for(int i=from;i<std::min(setup::size(),from+wl::slots*wl::banks);i++) {
        if(!wl::cached(i)) return setup::prepareRows(true,i) && cacheWifi();
    }
    return false;
}
inline bool copyWifi(int src,int dest,int height,int left,int width) {
    namespace wl=wifiList;
    // The blend unit copies native pixels with full opacity, avoiding a
    // second pass through the slower scaling and rotation unit.
    ppa_blend_oper_config_t op{};
    const bool clockwise=motion::rotation==1;
    op.in_fg.buffer=wl::nativeStrip[wl::bank((wl::offset+dest-wl::top)/wl::row)];
    op.in_fg.pic_w=wl::span;op.in_fg.pic_h=W;
    op.in_fg.block_w=height;op.in_fg.block_h=width;
    op.in_fg.block_offset_x=clockwise?wl::span-src-height:src;
    op.in_fg.block_offset_y=op.out.block_offset_y=clockwise?left:W-left-width;
    op.out.buffer=motion::fb;
    op.out.buffer_size=W*H*2;
    op.out.pic_w=H;op.out.pic_h=W;
    op.out.block_offset_x=clockwise?H-dest-height:dest;
    op.in_bg=op.in_fg;
    return compose(op,255);
}
inline void scrollWifi() {
    namespace wl=wifiList;
    if(!wl::tick(motion::scans,wl::shown)) {
        warmWifi();
        return;
    }
    auto before=esp_timer_get_time();
    if(!accelerated || !motion::fb || !setup::prepareRows(true) || !cacheWifi()) {setup::dirty=true;return;}
    // The two text columns are separated by empty space. Transfer just those
    // columns from the circular strip, splitting once at the wrap boundary.
    int src=wl::offset%(wl::slots*wl::row);
    int leftW=(wl::nameEnd-64+15)&~15;
    for(int y=0;y<wl::height;) {
        int n=std::min(wl::height-y,wl::slots*wl::row-src);
        if(!copyWifi(src,wl::top+y,n,64,leftW) ||
           !copyWifi(src,wl::top+y,n,784,416)) {setup::dirty=true;return;}
        y+=n; src=0;
    }
    if(wl::maximum) {
        uint16_t col[wl::height];
        for(int x=1222;x<1228;x++) {
            std::fill_n(col,wl::height,motion::native(track));
            std::fill_n(col+wl::thumbTop()-wl::top,wl::thumb(),motion::native(mint));
            motion::column(x,wl::top,wl::height,col);
        }
        motion::flush(1222,6);
    }
    wl::shown=wl::offset;
    wl::record(before);
}
struct View {
    M5Canvas *canvas=nullptr;
    bool ready=false,online=false,needsGraphs=false;
    uint32_t version=0,settingsVersion=0,hostVersion=0,catalogVersion=0;
    int section=0;
};
inline View views[5];
inline bool hit=false;
inline void initViews() {
    for(auto &v:views) {
        v.canvas=new M5Canvas(&M5.Display);
        v.canvas->setPsram(true);
        v.canvas->setColorDepth(16);
        if(!v.canvas->createSprite(W,H)) abort();
    }
    screen=views[0].canvas;
}
// Animate a small waveform while network discovery and TF indexing run.
// Only the waveform rectangle changes. No full-screen software resampling.
inline void splash() {
    if(!prefs::current.animate || !motion::fb) return;
    motion::pause();
    screen=views[0].canvas;
    fillArea(0,0,W,H,bg);
    text(640,410,"Pulse",68,white,480,Center,bg);
    text(640,478,string("TAB5    /    ")+esp_app_get_description()->version,18,sub,460,Center,bg);
    accelerated=present();
    intro=accelerated;
    int64_t begin=esp_timer_get_time();
    while(accelerated) {
        int64_t frame=esp_timer_get_time();
        float t=std::min(1.f,(frame-begin)/800000.f);
        fillArea(396,183,488,191,bg);
        for(int i=-11;i<=11;i++) {
            float d=i+12-t*25;
            float wave=expf(-.105f*d*d);
            float settle=std::clamp((t-.53f)*2.5f,0.f,1.f);
            float strength=std::max(wave,settle*std::max(0.f,1.f-.31f*abs(i)));
            int h=4+int(strength*(44+32*cosf(i*1.17f)));
            int x=640+20*i;
            box(x-6,278-h,12,h*2,mix(track,i<0?blue:mint,40+int(215*strength)),6);
        }
        accelerated=present(396,183,488,191);
        if(t>=1 || (touchQueue && uxQueueMessagesWaiting(touchQueue))) break;
        int64_t wait=17000-(esp_timer_get_time()-frame);
        if(wait>1000) vTaskDelay(pdMS_TO_TICKS(wait/1000));
    }
    motion::resume(history,false,false,true);
}
inline void scrollFeed() {
    if(!feed::tick()) return;
    if(!accelerated || !motion::fb || !setup::prepareFeed()) {setup::dirty=true;return;}
    auto old=screen;screen=feed::cache;
    int span=feed::slots*feed::row;
    for(int y=0;y<feed::height;) {
        int src=(feed::offset+y)%span;
        int n=std::min(feed::height-y,span-src);
        if(!present(feed::left,feed::top+y,feed::width,n,nullptr,src)) {
            setup::dirty=true;screen=old;return;
        }
        y+=n;
    }
    screen=old;
    if(feed::limit) {
        uint16_t col[feed::height];
        for(int x=1225;x<1230;x++) {
            std::fill_n(col,feed::height,motion::native(track));
            std::fill_n(col+feed::railY()-feed::top,feed::thumb(),motion::native(mint));
            motion::column(x,feed::top,feed::height,col);
        }
        motion::flush(1225,5);
    }
    feed::shown=feed::offset;
}
inline Snapshot lastOverview;
inline bool refreshRam=true,refreshPower=true,refreshCompute=true;
inline bool paint(const Snapshot &s,const Connection &link,bool allowInterrupt=true,bool liveUpdate=false) {
    auto &v=views[page];
    screen=v.canvas;
    updating=liveUpdate && v.ready && v.online && v.hostVersion==hostRev &&
        lastOverview.threads==s.threads && lastOverview.iface==s.iface;
    fillArea(0,0,W,(page==4 || !v.ready || v.online!=link.online)?H:90,bg);
    header(s,link);
    if(page==4) setup::draw(link);
    else if(page==3) {
        if(!v.ready || v.online!=link.online || v.settingsVersion!=settingsRev) settings();
    }
    else if(!link.online) {
        box(24,92,1232,604);
        screen->fillCircle(640,261,65,mix(panel,mint,20));
        for(int i=-2;i<=2;i++) {
            int h=69-abs(i)*23;
            box(636+16*i,261-h/2,9,h,mint,4);
        }
        text(640,388,s.host.empty()?L("Waiting for server","等待服务器数据"):L("Connection lost","数据连接已中断"),36,white,920,Center);
        text(640,456,link.configured?L("Waiting for USB or Wi-Fi data","正在尝试 USB 和 Wi-Fi 连接"):L("Connect USB or set up Wi-Fi in Network","请连接 USB 或在网络中配置 Wi-Fi"),22,sub,910,Center);
        text(640,513,L("Settings  >  Network  >  LAN server","设置  >  网络  >  局域网服务器"),18,faint,900,Center);
    } else if(!page) {
        // The VSYNC worker can paint straight into the display after a
        // page change. Do not rasterise a second graph in hidden canvases.
        liveSurface=allowInterrupt && accelerated && prefs::current.animate && motion::worker && motion::scans;
        const auto &old=lastOverview;
        refreshRam=!updating || old.used!=s.used || old.total!=s.total;
        refreshPower=!updating || old.systemW!=s.systemW || old.cpuW!=s.cpuW || old.gpuPower()!=s.gpuPower();
        refreshCompute=!updating || old.gpuCount!=s.gpuCount || old.modelCount!=s.modelCount ||
            old.cards!=s.cards || old.models!=s.models;
        // Stop a long overview repaint between cards if a real tap arrives.
        for(auto draw:{processor,ram,power,traffic,compute}) {
            if((draw==ram && !refreshRam) || (draw==power && !refreshPower) || (draw==compute && !refreshCompute)) continue;
            if(allowInterrupt && touchQueue && uxQueueMessagesWaiting(touchQueue)) {
                v.ready=false;
                updating=liveSurface=false;
                return false;
            }
            draw(s);
        }
        lastOverview=s;
        v.needsGraphs=liveSurface || updating;
        updating=liveSurface=false;
    } else detail(s);
    v.ready=true;
    v.online=link.online;
    v.catalogVersion=fw::catalogRevision;
    v.version=revision;
    v.settingsVersion=settingsRev;
    v.hostVersion=hostRev;
    v.section=group;
    return true;
}
// Prepare one hidden page at a time only after the foreground is up to date.
// All canvas writers run in the UI loop. The VSYNC task owns only the DSI surface.
inline void warm(const Snapshot &s,const Connection &link) {
    if(!link.online || page==4) return;
    for(int i=0;i<4;i++) {
        auto &v=views[i];
        if(i==page || (v.ready && v.online && v.version==revision && !v.section)) continue;
        int active=page,section=group;
        page=i; group=0;
        paint(s,link,true,i==0 && prefs::current.animate && accelerated && motion::worker && motion::scans);
        page=active; group=section; screen=views[active].canvas;
        break;
    }
}
// The clock ticks independently even if no monitoring data has ever arrived.
inline void tickClock() {
    screen=views[page].canvas;
    int width=showUpdate()?64:128;
    fillArea(1136,24,width,40,bg);
    drawClock();
    if(accelerated && present(1136,24,width,40)) return;
    const auto pixels=static_cast<lgfx::swap565_t *>(screen->getBuffer());
    M5.Display.startWrite();
    for(int y=24;y<64;y++) M5.Display.pushImage(1136,y,width,1,pixels+y*W+1136);
    M5.Display.endWrite();
}
// No full-screen fills, blending or animation while OTA is erasing flash.
// The progress strip is 4.7% of the display. Keep the same bounds on
// hardware without a working PPA path.
inline void installStrip(int percent) {
    screen=views[4].canvas;
    setup::installProgress(percent);
    if(accelerated && present(304,496,672,64)) return;
    const auto pixels=static_cast<lgfx::swap565_t *>(screen->getBuffer());
    M5.Display.startWrite();
    for(int y=496;y<560;y++) M5.Display.pushImage(304,y,672,1,pixels+y*W+304);
    M5.Display.endWrite();
}
inline void render(const Snapshot &s,const Connection &link,bool capture=false) {
    refreshSoon=false;
    bool installing=fw::action==fw::Action::Install;
    if(installing && fw::installVisible) {
        int progress=fw::percent.load();
        if(progress!=setup::lastPercent) installStrip(progress);
        setup::lastPercent=progress;
        return;
    }
    motion::holdAnimation=installing;
    static int previousPage=-1;
    static bool wasOnline=false;
    static string previousHost;
    static int subpage=0;
    if(page==4 && previousPage==4 && !capture && setup::editingOnly && setup::keyboard() && accelerated) {
        setup::editingOnly=false;
        screen=views[4].canvas;
        setup::inputs();
        if(present(40,188,1200,116)) return;
    }
    setup::editingOnly=false;
    bool switching=previousPage!=page || (page==4 && subpage!=setup::serial);
    subpage=setup::serial;
    bool fade=!installing && ((switching && previousPage>=0) || themeChanged || intro) && prefs::current.animate && !capture;
    bool reset=styleChanged || switching || wasOnline!=link.online || previousHost!=s.host;
    if(styleChanged) {
        for(auto &view:views) view.ready=false;
        styleChanged=false;
    }
    auto &v=views[page];
    // When a sample and a tap coincide, present the last complete page first.
    // Replace it immediately on the next loop, without waiting for more data.
    hit=page!=4 && switching && v.ready && v.online && link.online && v.section==group
        && v.hostVersion==hostRev && v.settingsVersion==settingsRev && v.catalogVersion==fw::catalogRevision
        && (v.version==revision || (!capture && revision-v.version==1));
    refreshSoon=hit && v.version!=revision;
    if(switching && previousPage>=0 && accelerated && page!=4) {
        // Acknowledge the tap in the tab strip before the larger transfer.
        // Draw in the target view so the previous page stays reusable.
        screen=v.canvas;
        if(!v.ready) fillArea(384,14,504,62,bg);
        if(!hit) tabs();
        present(384,14,504,62);
    }
    const bool live=!installing && prefs::current.animate && link.online;
    const bool liveGraphs=page==0 && live;
    bool partial=!reset && accelerated && motion::worker && motion::scans && live;
    if(!hit && !paint(s,link,!capture,partial && liveGraphs && !capture)) { refreshSoon=true; return; }
    screen=v.canvas;
    if(v.needsGraphs && (capture || !liveGraphs || !accelerated)) {
        if(page==0 && link.online) { processor(s); traffic(s); }
        v.needsGraphs=false;
    }
    intro=themeChanged=false;
    previousHost=s.host;
    previousPage=page;
    wasOnline=link.online;
    // Animated columns are owned by the VSYNC task. Keep sample updates
    // outside those bands, including during accelerations and network stalls.
    if(partial && liveGraphs) {
        accelerated=present(900,16,364,64) && present(32,104,472,136)
            && present(32,400,472,60) && present(32,460,192,220)
            && (!refreshRam || present(528,88,368,292))
            && (!refreshPower || present(904,88,352,292))
            && (!refreshCompute || present(528,388,736,312));
    } else if(partial) {
        accelerated=present(80,0,1200,88) && present(0,88,W,H-88);
    }
    if(partial && accelerated) {
        motion::pause();
        motion::resume(history,liveGraphs,true,false);
        return;
    }
    motion::pause();
    blends=blendMs=0;
    accelerated=(fade && crossfade()) || present();
    if(accelerated) { motion::resume(history,liveGraphs,live,true); return; }
    if(v.needsGraphs && !page && link.online) {
        processor(s); traffic(s); v.needsGraphs=false;
    }
    // Software fallback. Small bands keep the rotated source rows
    // in cache instead of reading the entire PSRAM image once per column.
    const auto pixels=static_cast<lgfx::swap565_t *>(screen->getBuffer());
    M5.Display.startWrite();
    for(int y=0;y<H;y+=16) M5.Display.pushImage(0,y,W,16,pixels+y*W);
    M5.Display.endWrite();
    motion::resume(history,false,false,true);
}
} // namespace ui
