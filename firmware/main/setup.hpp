#pragma once
#include "graphics.hpp"
#include "scroll.hpp"
#include "updates.hpp"
#include "feed.hpp"
#include <atomic>

namespace setup {
using namespace ui;
using fw::Action;
using github::Error;
enum class Page { Network, Wireless, Server, Proxy, Password, Repo, Releases, Files, Notes, Confirm, Remove, Clock };
inline Page view=Page::Network;
inline int parent=3,first=0,focus=0,mode=0;
inline bool shift=false,symbols=false,peek=false,editingOnly=false,forceOpen=false,dirty=true;
inline std::atomic<bool> scrollable{false};
inline int serial=0,lastPercent=-1;
inline int editZone=pulseClock::defaultZone;
inline int64_t syncRequested=0;
inline uint32_t syncBeforeRequest=0;
inline string note,entry[3],selected;
inline fw::Item picked;
inline std::vector<string> lines;
inline int lineOffset=0;
inline bool selectedLocal=false,fetchingMore=false;
inline constexpr int visibleLines=7;
inline const char *message(Error e) {
    switch(e) {
        case Error::Clock:return L("Set time in Settings > Network > Date & time.","请在设置 > 网络 > 日期和时间中校时");
        case Error::Offline:return L("Connect to Wi-Fi first.","请先连接无线网络");
        case Error::Proxy:return L("Proxy connection failed. Check type and port.","代理连接失败，请检查类型和端口");
        case Error::Connect:return L("Cannot reach GitHub. Check network or proxy.","无法访问 GitHub，请检查网络或代理");
        case Error::TLS:return L("TLS verification failed. Check date and network.","安全连接失败，请检查时间和网络");
        case Error::Rate:return L("GitHub access limited. Try again later.","访问受限，请稍后重试");
        case Error::Missing:return L("Repository or file not found. Check public access.","未找到仓库或文件，请检查公开访问权限");
        case Error::Card:return L("Check the TF card and free space.","请检查 TF 卡和可用空间");
        case Error::TooLarge:return L("Response or file too large.","响应或文件过大");
        case Error::Image:return L("Incompatible image. Use Tab5 Pulse for P4 v1.","固件不兼容，请选择适配 P4 v1 的固件");
        case Error::Hash:return L("Checksum mismatch. Download again.","校验失败，请重新下载");
        case Error::Write:return L("Update failed. The current firmware is still active.","更新失败，当前版本仍可使用");
        case Error::Cancel:return L("Download cancelled.","已取消下载");
        case Error::Format:return L("Invalid repository or response.","仓库地址或数据格式有误");
        case Error::Busy:return L("Please wait for the current operation.","请等待当前操作完成");
        case Error::Ok:return "";
        default:return L("Request failed. Check network and retry.","请求失败，请检查网络后重试");
    }
}
inline bool dialog(){return view==Page::Notes || view==Page::Confirm || view==Page::Remove;}
inline bool keyboard(){return view==Page::Password || view==Page::Repo || view==Page::Server || view==Page::Proxy;}
inline bool secret(){return view==Page::Password || (view==Page::Server && focus==2);}
inline bool locked(){return fw::action==Action::Install || fw::action==Action::Remove;}
inline bool list(){return view==Page::Wireless || view==Page::Releases || view==Page::Files || view==Page::Notes;}
inline int rows(){return view==Page::Wireless?6:4;}
inline int size(){return view==Page::Wireless?net::found.count:int((view==Page::Files?fw::local:fw::releases).size());}
inline void go(Page target) {
    for(auto &e:entry) {std::fill(e.begin(),e.end(),'\0');e.clear();}
    if(target==Page::Releases) {
        feed::setCount(fw::releases.size());
        if(view!=Page::Notes) feed::jump(0);
    }
    if(target!=Page::Notes) lines.clear();
    view=target;scrollable=list();
    first=focus=0;shift=symbols=peek=editingOnly=false;
    note.clear();dirty=true;serial++;
    if(target==Page::Wireless) {wifiList::reset(net::found.count);net::requestScan();}
    if(target==Page::Server) {
        string url=net::config.url;
        if(url.starts_with("http://")) url.erase(0,7);
        auto split=url.find(':');
        entry[0]=url.substr(0,split);
        entry[1]=split==string::npos?"8787":url.substr(split+1);
        entry[2]=net::config.token;
    }
    if(target==Page::Proxy) {
        entry[0]=net::extra.proxy;
        entry[1]=net::extra.port?fmt("%u",unsigned(net::extra.port)):"7890";
        mode=net::extra.mode;
    }
    if(target==Page::Repo) entry[0]=net::extra.repo;
    if(target==Page::Clock) {editZone=pulseClock::zone;syncRequested=0;}
}
inline void request(int p) {
    if(!*net::extra.repo) {go(Page::Repo);return;}
    if(!net::address) {note=message(Error::Offline);return;}
    if(fw::run(Action::List,{},p)) {note.clear();dirty=true;feed::blocked=false;fetchingMore=p>1;}
    else note=message(Error::Busy);
}
inline void open(Page p,int back) {
    parent=back;
    go(p);
    if(p==Page::Releases && *net::extra.repo && net::address && fw::releases.empty() && fw::action==Action::Idle) request(1);
}
inline void browseUpdates() {
    open(Page::Releases,3);
    if(fw::hasUpdate()) feed::jump(fw::suggested);
}
inline void autoLoad(bool onSetup) {
    if(!net::address || !*net::extra.repo || fw::action!=Action::Idle) return;
    if(onSetup && view==Page::Releases && !feed::blocked &&
        release::needMore(feed::shown/feed::row,size(),fw::more)) {
        request(fw::page+1);
    } else if(!onSetup && net::ms()>=fw::nextCheck && pulseClock::ready()) {
        // Only the public release metadata is requested automatically.
        if(fw::run(Action::Check)) fw::nextCheck=net::ms()+900000;
    }
}
inline void completed(fw::Result &r) {
    dirty=true;editingOnly=false;
    if(r.action==Action::List || r.action==Action::Check) {
        fetchingMore=false;
        feed::blocked=r.error!=Error::Ok;
        if(view!=Page::Releases) return;
        if(r.error==Error::Ok) {
            feed::setCount(size());
            if(r.page==1) feed::jump(0);
            note=fw::releases.empty()?L("No published releases.","暂无发布版本"):"";
        }
    } else if(r.action==Action::Verify || r.action==Action::Download) {
        if(r.error==Error::Ok) {picked=r.file;go(Page::Confirm);forceOpen=true;}
        else if(r.action==Action::Verify) {go(Page::Files);forceOpen=true;}
    } else if(r.action==Action::Install && r.error!=Error::Ok) go(Page::Files);
    else if(r.action==Action::Remove) go(Page::Files);
    if(r.error!=Error::Ok) note=message(r.error);
}
inline void button(int x,int y,int w,int h,const string &textValue,Color accent,bool solid=false,int fs=22) {
    Color fill=solid?accent:mix(panel,accent,34);
    box(x,y,w,h,fill,13);
    text(x+w/2,y+h/2,textValue,fs,solid?bg:accent,w-14,Center,fill);
}
inline string value(const string &v,bool hide,int maxWidth) {
    string label=hide?string(v.size(),'*'):v;
    while(!label.empty() && width(label,22)>maxWidth) label.erase(0,1);
    return label;
}
inline void nav(const string &heading) {
    button(48,112,117,54,L("< Back","< 返回"),sub);
    text(192,139,heading,28,white,500);
}
inline void network(const Connection &link) {
    box(24,92,1232,604);
    nav(L("Network","网络"));
    text(915,138,link.online?fmt(L("%s   /   %d s ago","%s   /   %d 秒前"),link.usb?"USB":"Wi-Fi",link.age):L("Waiting for server","等待服务器数据"),18,sub,350,Right);
    badge(1220,138,link.wifi?link.ip:L("Offline","离线"),link.wifi?mint:gold,270);
    for(int i=0;i<3;i++) {
        const int y=195+i*137;
        const Color c=i==0?mint:i==1?blue:violet;
        box(54,y,1172,118,bg,18);
        screen->fillCircle(112,y+59,32,mix(bg,c,30));
        icon(112,y+59,i==0?Link:i==1?Chip:Layers,c);
        text(173,y+36,i==0?"Wi-Fi":i==1?L("LAN server","局域网服务器"):L("GitHub proxy","GitHub 代理"),22,white,610,Left,bg);
        string label;
        if(!i) label=*net::config.ssid?net::config.ssid:L("Choose a 2.4 GHz network","选择一个 2.4 GHz 无线网络");
        if(i==1) label=*net::config.url?net::config.url:L("Enter an IP address and port","输入 IP 地址和端口");
        if(i==2) label=net::extra.mode?fmt("%s    %s:%u",net::extra.mode==1?"HTTP":"SOCKS5",net::extra.proxy,unsigned(net::extra.port)):L("Off   /   Direct connection","关闭   /   直接连接");
        text(173,y+81,label,18,sub,745,Left,bg);
        button(986,y+30,210,58,i==0?L("Scan networks","扫描网络"):L("Configure","配置"),c);
    }
    string tip=L("GitHub uses the proxy. Local server traffic stays on your LAN.","代理仅用于 GitHub，局域网服务器始终直连");
    if(!note.empty()) tip=note;
    else if(link.http==-2) tip=L("Radio initialization failed. Restart the device.","无线模块启动失败，请重启设备");
    else if(link.reason==201 && !link.wifi) tip=L("Network not found. Check the 2.4 GHz SSID.","找不到该网络，请检查 2.4 GHz 网络名称");
    else if((link.reason==202 || link.reason==15 || link.reason==204) && !link.wifi)
        tip=L("Authentication failed. Check the password.","认证失败，请检查密码");
    else if(link.http==401) tip=L("Server needs a valid token. Edit LAN server.","服务器需要有效令牌，请修改局域网服务器配置");
    else if(link.http==-1) tip=L("Server unavailable. Check address and firewall.","服务器不可用，请检查地址和防火墙");
    else if(link.http==200) tip=L("LAN server connected.","局域网服务器已连接");
    text(58,647,tip,18,sub,898);
    button(986,617,210,58,L("Date & time","日期和时间"),pulseClock::ready()?mint:gold);
}
inline string clockText(bool shortForm=false) {
    tm t{};
    if(!pulseClock::local(t,pulseClock::zone)) return shortForm?"--:--":"--:--:--";
    return shortForm?fmt("%02d:%02d",t.tm_hour,t.tm_min):fmt("%02d:%02d:%02d",t.tm_hour,t.tm_min,t.tm_sec);
}
inline void dateTime() {
    box(24,92,1232,604);
    nav(L("Date & time","日期和时间"));
    using pulseClock::Source;
    auto src=pulseClock::source.load();
    tm t{};
    bool valid=pulseClock::local(t,editZone);
    const char *state=!valid?L("Not set","未校时"):src==Source::Network?L("Network time","网络时间"):
        src==Source::Manual?L("Manual time","手动时间"):L("Device clock","设备时钟");
    badge(1220,139,state,valid?mint:gold,340);
    box(54,193,641,153,bg,18);
    text(85,235,L("Current device time","当前设备时间"),22,sub,575,Left,bg);
    text(85,295,valid?fmt("%04d-%02d-%02d    %02d:%02d:%02d",t.tm_year+1900,t.tm_mon+1,t.tm_mday,
        t.tm_hour,t.tm_min,t.tm_sec):"---- -- --    --:--:--",36,white,580,Left,bg);
    text(58,401,L("Time zone","时区"),22,sub,167);
    button(261,370,80,62,"-",blue);
    text(476,401,fmt("UTC%c%02d:%02d",editZone<0?'-':'+',abs(editZone)/60,abs(editZone)%60),28,white,236,Center);
    button(613,370,80,62,"+",blue);
    text(58,476,L("Manual time  /  enter 12 digits","手动校时  /  输入 12 位数字"),22,sub,625);
    string mask="YYYY-MM-DD  HH:MM";
    size_t n=0;
    for(char &c:mask) if(c>='A' && c<='Z' && n<entry[0].size()) c=entry[0][n++];
    text(58,537,mask,36,entry[0].empty()?faint:mint,625);
    string tip=L("Leave blank to change only the time zone.","留空可只保存时区");
    if(pulseClock::rtcFailed) tip=L("RTC write failed. Check time after reboot.","时钟写入失败，重启后请检查时间");
    if(syncRequested) {
        if(pulseClock::syncCount!=syncBeforeRequest && valid) syncRequested=0;
        else tip=net::ms()-syncRequested<18000?L("Syncing via Wi-Fi...","正在通过无线网络校时..."):
            L("No NTP reply. Set the time manually.","未收到 NTP 响应，请手动校时");
    }
    text(58,636,note.empty()?tip:note,18,note.empty()?sub:gold,631);
    for(int i=0;i<12;i++) {
        string label=i==9?L("Clear","清空"):i==11?L("Delete","退格"):fmt("%d",(i+1)%11);
        button(730+i%3*168,193+i/3*99,155,86,label,i==9?gold:i==11?blue:white,false,(i==9||i==11)?22:28);
    }
    button(730,599,238,75,L("Sync now","立即校时"),blue);
    button(982,599,239,75,L("Save","保存"),mint,true);
}
inline void clockTap(int x,int y,bool physical) {
    note.clear();
    if(y>=370 && y<432) {
        if(x>=261 && x<341) editZone=std::max(-720,editZone-15);
        if(x>=613 && x<693) editZone=std::min(840,editZone+15);
    }
    if(y>=193 && y<589 && x>=730 && x<1221 && (x-730)%168<155 && (y-193)%99<86) {
        int i=(y-193)/99*3+(x-730)/168;
        if(i==9) entry[0].clear();
        else if(i==11) { if(!entry[0].empty()) entry[0].pop_back(); }
        else if(entry[0].size()<12) entry[0]+=char('0'+(i+1)%11);
    }
    if(!physical || y<599 || y>=674 || x<730 || x>=1221) return;
    if(x<968) {
        if(!net::address) {note=message(Error::Offline);return;}
        syncBeforeRequest=pulseClock::syncCount;
        pulseClock::resync=true;
        syncRequested=net::ms();
        return;
    }
    if(x<982) return;
    auto utc=pulseClock::parseLocal(entry[0],editZone);
    if(!entry[0].empty() && utc<0) {
        note=L("Check the date and time. Use YYYYMMDDhhmm.","请按年月日时分输入有效的 12 位数字");return;
    }
    if(editZone!=pulseClock::zone && !net::blob("utc_offset",&editZone,sizeof(editZone),true)) {
        note=L("Cannot save to device storage.","无法保存到机内存储");return;
    }
    pulseClock::zone=editZone;
    if(utc>=0 && !pulseClock::setManual(utc)) {
        note=L("Cannot set clock.","无法设置时间");return;
    }
    if(utc>=0) fw::nextCheck=0;
    go(Page::Network);
}
inline void rail(int x,int top,int h) {
    if(size()<=rows()) return;
    box(x,top,6,h,track,3);
    int thumb=std::max(20,h*rows()/size());
    box(x,top+(h-thumb)*first/(size()-rows()),6,thumb,mint,3);
}
inline void wifiRow(int index,int y) {
    auto &ap=net::found.items[index];
    bool current=net::address && !strcmp(net::config.ssid,ap.ssid);
    for(int j=0;j<4;j++) box(70+j*9,y+9-j*5,6,7+j*5,j==0 || ap.rssi>-90+10*j?mint:track,2);
    wifiList::nameEnd=std::max(wifiList::nameEnd,std::min(784,160+width(ap.ssid,22)));
    text(141,y,ap.ssid,22,current?mint:white,630);
    text(905,y,fmt("%d dBm",int(ap.rssi)),18,sub,148,Right);
    text(1150,y,current?L("Connected","已连接"):ap.secured?L("Secured","已加密"):L("Open","开放"),18,current?mint:sub,210,Right);
    text(1188,y,">",22,mint);
}
// Only newly exposed SSIDs need glyph rasterization, even during a fast swipe.
inline bool prepareRows(bool nativeOnly=false,int preload=-1) {
    namespace list=wifiList;
    if(!list::ensure()) return false;
    auto old=screen;
    screen=list::strip;
    int from=list::offset/list::row;
    int count=list::shown==list::offset && !list::dragging && !list::active?list::slots:list::visible+1;
    if(preload>=0) {from=preload;count=1;}
    for(int i=from;i<std::min(size(),from+count);i++) {
        if(nativeOnly && list::cached(i)) continue;
        int slot=i%list::slots;
        if(list::key[slot]==i) {
            if(!list::cached(i)) list::pending|=1U<<slot;
            continue;
        }
        fillArea(0,slot*list::row,W,list::row,panel);
        wifiRow(i,slot*list::row+list::row/2);
        list::key[slot]=i;
        if(!list::cached(i)) list::pending|=1U<<slot;
    }
    screen=old;
    return true;
}
inline void wireless() {
    box(24,92,1232,604);
    nav(L("Choose Wi-Fi","选择无线网络"));
    if(*net::config.ssid) button(836,112,175,54,L("Forget","忘记网络"),pink);
    button(1028,112,192,54,net::scanning?L("Scanning...","扫描中..."):L("Scan again","重新扫描"),mint);
    screen->drawFastHLine(56,185,1160,stroke);
    namespace list=wifiList;
    if(size() && prepareRows()) {
        auto src=static_cast<uint16_t*>(list::strip->getBuffer());
        auto dst=static_cast<uint16_t*>(screen->getBuffer());
        for(int y=0;y<std::min(list::height,size()*list::row);y++) {
            int line=(list::offset+y)%(list::slots*list::row);
            memcpy(dst+(list::top+y)*W+56,src+line*W+56,1160*2);
        }
    } else if(size()) {
        for(int i=0;i<6 && i+list::offset/list::row<size();i++)
            wifiRow(i+list::offset/list::row,list::top+i*list::row+list::row/2);
    }
    list::shown=list::offset;
    if(!size()) text(640,385,net::scanning?L("Scanning 2.4 GHz...","正在扫描 2.4 GHz..."):
        net::found.result==ESP_OK?L("No networks found","未找到网络"):L("Scan failed. Try again.","扫描失败，请重试"),28,sub,980,Center);
    if(list::maximum) {
        fillArea(1222,list::top,6,list::height,track);
        fillArea(1222,list::thumbTop(),6,list::thumb(),mint);
    }
    text(61,650,note.empty()?fmt(L("%d networks    /    Swipe to scroll","%d 个网络    /    上下滑动"),size()):note,18,sub,825);
    button(978,622,109,50,L("Up","向上"),blue,false,18);
    button(1102,622,109,50,L("Down","向下"),blue,false,18);
}
inline const char *progressLabel() {
    if((fw::action==Action::List || fw::action==Action::Check || fw::action==Action::Download) && !pulseClock::ready())
        return L("Syncing time via Wi-Fi...","正在通过无线网络校时...");
    switch(fw::action) {
        case Action::Install:return L("Installing. Keep power connected.","正在安装，请保持供电");
        case Action::Check:
        case Action::List:return fetchingMore?L("Loading older releases...","正在载入历史版本..."):L("Loading releases...","正在获取版本...");
        case Action::Download:return L("Downloading to TF card","正在下载到 TF 卡");
        case Action::Verify:return L("Checking firmware...","正在校验固件...");
        case Action::USB:return L("Receiving over USB","正在通过 USB 接收");
        case Action::Remove:return L("Removing file...","正在删除文件...");
        default:return L("Reading TF card...","正在读取 TF 卡...");
    }
}
inline void releaseRow(int index,int y) {
    const auto &item=fw::releases[index];
    const bool newest=index==fw::suggested;
    const auto tint=newest?mix(bg,mint,22):bg;
    box(440,y+3,775,91,tint,14);
    if(newest) box(441,y+21,5,55,mint,2);
    text(462,y+30,item.title,22,white,510,Left,tint);
    string info="TAG   "+item.tag+(item.preview?"   /   PRE":"");
    if(!item.url.empty()) info+=fmt("    /    %.2f MiB",item.size/1048576.);
    text(462,y+66,info,18,sub,510,Left,tint);
    if(item.url.empty()) text(1190,y+48,L("No binary","无兼容固件"),18,faint,204,Right,tint);
    else button(983,y+21,216,55,newest?L("Update available","有更新可用"):L("Details   >","查看详情   >"),newest?mint:blue,false,18);
}
inline bool prepareFeed() {
    if(!feed::ready()) return false;
    auto old=screen;screen=feed::cache;
    int from=feed::offset/feed::row;
    for(int i=from;i<std::min(size(),from+feed::visible+1);i++) {
        int slot=i%feed::slots;
        if(feed::keys[slot]==i) continue;
        fillArea(feed::left,slot*feed::row,feed::width,feed::row,panel);
        releaseRow(i,slot*feed::row);
        feed::keys[slot]=i;
    }
    screen=old;
    return true;
}
inline void drawFeed() {
    if(!size()) return;
    if(prepareFeed()) {
        auto src=static_cast<uint16_t*>(feed::cache->getBuffer());
        auto dst=static_cast<uint16_t*>(screen->getBuffer());
        for(int y=0;y<std::min(feed::height,size()*feed::row);y++) {
            int r=(feed::offset+y)%(feed::row*feed::slots);
            memcpy(dst+(feed::top+y)*W+feed::left,src+r*W+feed::left,feed::width*2);
        }
    } else {
        feed::offset=feed::offset/feed::row*feed::row;
        int start=feed::offset/feed::row;
        for(int i=0;i<4 && start+i<size();i++) releaseRow(start+i,feed::top+i*feed::row);
    }
    if(feed::limit) {
        fillArea(1225,feed::top,5,feed::height,track);
        fillArea(1225,feed::railY(),5,feed::thumb(),mint);
    }
    feed::shown=feed::offset;
}
inline void describe(const fw::Item &item) {
    picked=item;selectedLocal=false;
    if(!item.digest.empty()) for(const auto &f:fw::local) {
        if(f.tag==item.tag && f.source==item.source && f.digest==item.digest) {
            picked.id=f.id;picked.version=f.version;selectedLocal=true;break;
        }
    }
    go(Page::Notes);lineOffset=0;lines.clear();
    auto body=release::notes(item.body,prefs::current.chinese);
    if(body.empty()) body=L("No release notes were provided.","发布者没有提供本次更新说明。");
    // Wrap at UTF-8 code point boundaries, preferring a word boundary.
    string part;
    for(const char *p=body.c_str();*p;) {
        if(*p=='\n') {if(!part.empty()) lines.push_back(part);part.clear();++p;continue;}
        auto start=p;codepoint(p);
        auto glyph=string(start,p);
        if(!part.empty() && width(part+glyph,22)>858) {
            auto space=part.find_last_of(' ');
            if(space!=string::npos && space>part.size()/2) {
                lines.push_back(part.substr(0,space));part.erase(0,space+1);
            } else {lines.push_back(part);part.clear();}
        }
        if(!part.empty() || glyph!=" ") part+=glyph;
    }
    if(!part.empty()) lines.push_back(part);
}
inline void description() {
    box(151,96,978,593);
    text(198,144,L("What's new","本次更新"),28,white,365);
    badge(1080,144,picked.tag,mint,476);
    text(198,198,picked.title,22,blue,866);
    screen->drawFastHLine(198,228,876,stroke);
    for(int i=0;i<visibleLines && i+lineOffset<int(lines.size());i++)
        text(198,258+i*36,lines[lineOffset+i],22,white,862);
    if(lines.size()>visibleLines) {
        int h=std::max(14,int(250*visibleLines/lines.size()));
        fillArea(1082,239,5,250,track);
        fillArea(1082,239+(250-h)*lineOffset/(int(lines.size())-visibleLines),5,h,mint);
    }
    string hint=selectedLocal?L("Already downloaded. Review the saved file.","此版本已下载，可查看卡中固件。"):
        picked.url.empty()?L("Missing tab5_pulse.bin","此版本不含 tab5_pulse.bin"):
        fmt(L("Download   %.2f MiB   /   Confirm installation separately","下载   %.2f MiB   /   安装前仍会再次确认"),picked.size/1048576.);
    if(lines.size()>visibleLines && note.empty()) hint+=L("    /    Swipe for more","    /    可上下滑动");
    text(198,536,note.empty()?hint:note,18,note.empty()?sub:gold,885);
    button(198,582,370,69,L("Cancel","取消"),sub);
    auto label=selectedLocal?L("Review saved file","查看已下载固件"):L("Confirm download","确认下载");
    button(592,582,490,69,label,picked.url.empty()?faint:mint,!picked.url.empty());
}
inline void updates() {
    bool files=view==Page::Files;
    box(24,92,372,604);box(412,92,844,604);
    button(49,115,109,50,L("< Back","< 返回"),sub,false,18);
    badge(366,140,esp_app_get_description()->version,mint,185);
    text(52,219,L("Firmware","系统更新"),36);
    text(52,271,*net::extra.repo?net::extra.repo:L("No repository","尚未填写仓库"),18,sub,313);
    button(52,306,316,59,L("Repository","仓库地址"),blue);
    button(52,391,316,62,"GitHub Releases",mint,!files);
    button(52,471,316,62,fmt(L("Downloaded   /   %d","已下载   /   %d"),int(fw::local.size())),mint,files);
    text(53,588,prefs::card?L("TF card ready","TF 卡已就绪"):L("Insert TF card and reboot","请插入 TF 卡并重启"),18,prefs::card?sub:gold,320);
    text(53,640,L("USB transfers appear here.","USB 传入的固件也在此处显示"),18,sub,320);
    text(443,139,files?L("On this device","本机固件"):L("Releases","发布版本"),28);
    if(!files) {
        text(991,139,fmt(L("%d loaded","已载入 %d 项"),size()),18,sub,255,Right);
        button(1055,111,167,54,L("Refresh","刷新"),mint);
        drawFeed();
    } else {
        for(int i=0;i<4 && i+first<size();i++) {
            auto &f=fw::local[first+i];
            int y=189+i*101;
            box(440,y,775,91,bg,14);
            text(459,y+27,f.version,22,white,480,Left,bg);
            string info=f.source+(f.tag.empty()?"":"   /   "+f.tag);
            text(459,y+63,info,18,sub,490,Left,bg);
            button(1087,y+20,113,51,L("Delete","删除"),pink,false,18);
            text(1060,y+45,fmt("%.1f MiB",f.size/1048576.),18,mint,109,Right,bg);
        }
        rail(1224,190,386);
    }
    if(!size() && fw::action==Action::Idle) {
        screen->fillCircle(834,308,45,mix(panel,mint,27));icon(834,308,Layers,mint);
        text(834,394,files?L("No saved firmware","暂无已下载固件"):!*net::extra.repo?L("Enter a GitHub repository","请填写 GitHub 仓库地址"):L("No releases loaded","暂无版本列表"),28,white,740,Center);
        text(834,449,files?L("Download a release or send a .bin by USB","从仓库下载或用 USB 发送 .bin 文件"):L("Choose a public repository, then refresh.","请填写公开仓库地址后刷新"),18,sub,730,Center);
    }
    if(fw::action!=Action::Idle) {
        text(445,621,progressLabel(),18,mint,530);
        bar(445,655,547,fw::percent.load(),mint,8);
        if(fw::action==Action::Download || fw::action==Action::List || fw::action==Action::Check) button(1060,610,148,55,L("Cancel","取消"),gold);
    } else {
        string hint=files?L("Tap a file to install. Older builds are allowed.","点击文件安装，允许选择旧版本回退"):
            !net::address?L("Connect to Wi-Fi first.","请先连接无线网络"):L("Swipe for older versions. Tap to read the release notes.","上滑查看历史版本，轻触版本阅读更新说明。");
        bool retry=!files && feed::blocked && fw::more;
        text(443,643,note.empty()?hint:note,18,note.empty()?sub:gold,files?540:retry?570:754);
        if(retry) button(1058,612,152,55,L("Retry","重试"),gold,false,18);
        if(files) {
            button(1004,612,98,55,L("Up","向上"),blue,false,18);
            button(1112,612,98,55,L("Down","向下"),blue,false,18);
        }
    }
}
inline void installProgress(int percent) {
    fillArea(304,496,672,64,panel);
    text(640,514,fmt("%d%%",percent),22,mint,180,Center);
    bar(309,539,662,percent,mint);
}
inline void modal() {
    bool del=view==Page::Remove;
    auto c=del?pink:mint;
    box(209,107,862,559);
    screen->fillCircle(640,177,41,mix(panel,c,26));icon(640,177,del?Layers:Chip,c);
    text(640,265,locked()?progressLabel():del?L("Delete firmware?","删除固件？"):L("Firmware ready","固件已就绪"),locked()?28:36,white,800,Center);
    text(640,334,string(esp_app_get_description()->version)+"   >   "+picked.version,28,c,790,Center);
    text(640,392,picked.source+(picked.tag.empty()?"":"    /    "+picked.tag)+fmt("    /    %.2f MiB",picked.size/1048576.),18,sub,780,Center);
    text(640,440,"SHA-256   "+picked.digest.substr(0,24)+"..."+picked.digest.substr(56),18,faint,792,Center);
    if(locked()) { installProgress(fw::percent.load()); return; }
    text(640,498,del?L("Only this download will be removed.","只删除这个下载文件"):
        L("Install trusted builds only. Cancel keeps the file.","仅安装可信来源的固件。取消后文件仍会保留"),18,gold,803,Center);
    button(278,551,335,71,L("Cancel","取消"),sub);
    button(665,551,335,71,del?L("Delete","删除"):L("Install & restart","确认更新并重启"),c,true);
}

inline void fieldBox(int x,int w,int id,const char *hint) {
    Color fill=id==focus?mix(bg,mint,19):bg;
    box(x,196,w,69,fill,13);
    bool hidden=(view==Page::Password || (view==Page::Server && id==2)) && !(peek && focus==id);
    text(x+18,230,entry[id].empty()?hint:value(entry[id],hidden,w-42),22,entry[id].empty()?faint:white,w-36,Left,fill);
    if(id==focus) box(x+17,259,w-34,3,mint,1);
}
inline void inputs() {
    fillArea(44,190,1190,119,panel);
    if(view==Page::Server) {
        fieldBox(52,444,0,L("Server IPv4","服务器 IPv4"));
        fieldBox(511,160,1,L("Port","端口"));
        fieldBox(687,535,2,L("Token (optional)","令牌（可选）"));
    } else if(view==Page::Proxy) {
        fieldBox(52,905,0,L("Proxy host or IP","代理主机或 IP"));
        fieldBox(971,251,1,L("Port","端口"));
    } else fieldBox(52,1170,0,view==Page::Repo?"owner/repository    /    https://github.com/owner/repository":L("Wi-Fi password","无线网络密码"));
    string hint=view==Page::Server?L("IP address  /  port  /  optional server token","依次填写 IP 地址、端口和可选的服务器令牌"):
        view==Page::Repo?L("Public GitHub repository. No token required.","公开 GitHub 仓库，无需令牌"):
        view==Page::Proxy?L("GitHub only. Proxies without authentication are supported.","仅用于 GitHub，支持免认证代理"):
        L("Passwords are saved on this device only.","密码仅保存到设备内部");
    text(56,289,note.empty()?hint:note,18,note.empty()?sub:gold,1120);
}
inline string keys(int i) {
    if(i==0) return "1234567890.-";
    if(symbols) {
        if(i==1) return "!@#$%^&*()_+";
        if(i==2) return "[]{}|\\:;\"'<>"; 
        return ",?/~" + string(1,char(96)) + "=+-_!@#";
    }
    if(i==1) return shift?"QWERTYUIOP@/":"qwertyuiop@/";
    if(i==2) return shift?"ASDFGHJKL_:+":"asdfghjkl_:+";
    return shift?"ZXCVBNM,#%&?":"zxcvbnm,#%&?";
}
inline void form() {
    box(24,92,1232,604);
    nav(view==Page::Password?selected:view==Page::Server?L("LAN server","局域网服务器"):
        view==Page::Repo?L("GitHub repository","GitHub 仓库地址"):L("GitHub proxy","GitHub 代理"));
    if(view==Page::Proxy) for(int i=0;i<3;i++) button(680+i*184,111,172,54,
        i==0?L("Off","关闭"):i==1?"HTTP":"SOCKS5",mode==i?mint:sub,mode==i);
    if(secret()) button(1032,111,190,56,peek?L("Hide","隐藏"):L("Show","显示"),blue);
    inputs();
    for(int i=0;i<4;i++) {
        string row=keys(i);
        for(int j=0;j<12;j++) {
            int x=52+j*98,y=316+i*70;
            box(x,y,89,60,track,12);
            text(x+44,y+30,string(1,row[j]),28,white,76,Center,track);
        }
    }
    button(52,604,142,65,"Shift",shift?mint:sub,shift);
    button(204,604,127,65,symbols?"ABC":"#+=",symbols?mint:sub,symbols);
    button(341,604,149,65,L("Clear","清空"),gold);
    button(500,604,248,65,L("Space","空格"),sub);
    button(758,604,177,65,L("Delete","退格"),sub);
    button(945,604,274,65,view==Page::Password?L("Connect","连接"):view==Page::Repo?L("Load releases","获取版本"):L("Save","保存"),mint,true);
}
inline void draw(const Connection &link) {
    if(view==Page::Notes) description();
    else if(dialog()) modal();
    else if(view==Page::Network) network(link);
    else if(view==Page::Clock) dateTime();
    else if(view==Page::Wireless) wireless();
    else if(keyboard()) form();
    else updates();
}
inline void scroll(int step) {
    if(view==Page::Wireless) {wifiList::step(step);return;}
    if(view==Page::Notes) lineOffset=std::clamp(lineOffset+step,0,std::max(0,int(lines.size())-visibleLines));
    else first=std::clamp(first+step,0,std::max(0,size()-rows()));
    dirty=true;
}
inline int port() {
    auto n=github::digits(entry[1],10);
    return n>0 && n<65536?int(n):0;
}
inline bool saveWifi(const string &password) {
    auto c=net::config;
    memset(c.ssid,0,sizeof(c.ssid));memset(c.password,0,sizeof(c.password));
    memcpy(c.ssid,selected.data(),selected.size());
    memcpy(c.password,password.data(),password.size());
    if(!net::save(c)) return false;
    go(Page::Network);return true;
}
inline void commitForm() {
    note.clear();
    auto opt=net::extra;
    bool ok=false;
    if(view==Page::Password) {
        if(entry[0].size()<8 || entry[0].size()>63) {note=L("Enter 8 to 63 characters.","密码长度为 8 至 63 个字符");return;}
        ok=saveWifi(entry[0]);
    } else if(view==Page::Server) {
        in_addr addr{};
        if(inet_pton(AF_INET,entry[0].c_str(),&addr)!=1 || !port()) {note=L("Check the IPv4 address and port.","请检查 IPv4 地址和端口");return;}
        auto c=net::config;
        snprintf(c.url,sizeof(c.url),"http://%s:%d",entry[0].c_str(),port());
        memset(c.token,0,sizeof(c.token));
        memcpy(c.token,entry[2].data(),entry[2].size());
        ok=net::save(c);
        if(ok) go(Page::Network);
    } else if(view==Page::Proxy) {
        if(mode && (!port() || entry[0].empty() || entry[0].find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-")!=string::npos)) {
            note=L("Enter a host without a scheme and a port from 1 to 65535.","请输入不含协议的主机名和有效端口");return;
        }
        opt.mode=mode;opt.port=port();
        snprintf(opt.proxy,sizeof(opt.proxy),"%s",entry[0].c_str());
        ok=net::saveExtra(opt);
        if(ok) go(Page::Network);
    } else {
        auto repo=github::repository(entry[0]);
        if(repo.empty()) {note=L("Use owner/repository or its GitHub URL.","请填写用户名/仓库名或完整 GitHub 地址");return;}
        if(fw::action!=Action::Idle) {note=message(Error::Busy);return;}
        snprintf(opt.repo,sizeof(opt.repo),"%s",repo.c_str());
        ok=net::saveExtra(opt);
        if(ok) {
            fw::clearCatalog();feed::blocked=false;
            go(Page::Releases);request(1);
        }
    }
    if(!ok) note=L("Cannot save to device storage.","无法保存到机内存储");
}
inline void keyTap(int x,int y) {
    if(y>=106 && y<177) {
        if(view==Page::Proxy && x>=680 && x<1232) mode=(x-680)/184;
        else if(secret() && x>=1032) peek=!peek;
        return;
    }
    if(y>=193 && y<266) {
        if(view==Page::Server) focus=x<503?0:x<680?1:2;
        if(view==Page::Proxy) focus=x<962?0:1;
        peek=false;
        return;
    }
    char input=0;
    if(y>=316 && y<596 && x>=52 && x<1228) input=keys((y-316)/70)[(x-52)/98];
    else if(y>=602 && y<680 && x>=50 && x<1224) {
        if(x<199) {shift=!shift;symbols=false;return;}
        if(x<337) {symbols=!symbols;shift=false;return;}
        if(x<495) entry[focus].clear();
        else if(x<753) input=' ';
        else if(x<940) {if(!entry[focus].empty()) entry[focus].pop_back();}
        else {commitForm();return;}
    } else return;
    size_t maxLen=view==Page::Password?63:view==Page::Repo?170:focus==2?96:focus==1?5:view==Page::Server?15:128;
    if(input && entry[focus].size()<maxLen) {
        if(focus==1 && !isdigit(input)) return;
        if(view==Page::Server && !focus && !isdigit(input) && input!='.') return;
        if(view!=Page::Password && input==' ') return;
        entry[focus]+=input;
    }
    if(view==Page::Server && (focus==0 || focus==1)) entry[2].clear();
    note.clear();editingOnly=true;
}
inline bool back() {
    if(view==Page::Network || view==Page::Releases || view==Page::Files) return true;
    go(view==Page::Repo?Page::Releases:dialog()?Page::Files:Page::Network);
    return false;
}
// Returns true only when navigating back to a dashboard tab.
inline bool tap(int x,int y,bool physical) {
    if(locked()) return false;
    dirty=true;editingOnly=false;
    if(view==Page::Notes) {
        if(y>=572 && y<=661) {
            if(x>=188 && x<=578) go(Page::Releases);
            else if(physical && x>=582 && x<=1092) {
                if(selectedLocal) go(Page::Confirm);
                else if(picked.url.empty()) note=L("Missing tab5_pulse.bin","此版本不含 tab5_pulse.bin");
                else if(!prefs::card) note=message(Error::Card);
                else if(!net::address) note=message(Error::Offline);
                else if(fw::run(Action::Download,picked)) go(Page::Releases);
                else note=message(Error::Busy);
            }
        }
        return false;
    }
    if(dialog()) {
        if(y>=548 && y<625 && x>=277 && x<=615) go(Page::Files);
        else if(physical && y>=548 && y<625 && x>=665 && x<=1001) {
            if(prefs::pending || prefs::saving || !fw::run(view==Page::Remove?Action::Remove:Action::Install,picked)) {
                go(Page::Files);note=message(Error::Busy);
            }
        }
        return false;
    }
    if(x>=42 && x<=175 && y>=108 && y<=174) return back();
    if(view==Page::Clock) clockTap(x,y,physical);
    else if(view==Page::Network) {
        if(x>=986 && x<1196 && y>=617 && y<675) go(Page::Clock);
        else if(x>=50 && x<1227 && y>=195 && y<605 && (y-195)%137<118) {
            int row=(y-195)/137;
            go(row==0?Page::Wireless:row==1?Page::Server:Page::Proxy);
        }
    } else if(keyboard()) {
        if(physical || (!secret() && y<600)) keyTap(x,y);
    } else if(view==Page::Wireless) {
        if(y>=110 && y<=170 && x>=1028) net::requestScan();
        else if(physical && y>=110 && y<=170 && x>=836 && *net::config.ssid) {
            if(note==L("Tap Forget again to confirm.","再次点击确认忘记网络")) {selected.clear();saveWifi("");}
            else note=L("Tap Forget again to confirm.","再次点击确认忘记网络");
        } else if(y>=620 && x>=978) {scroll(x<1094?-6:6);dirty=false;}
        else if(y>=wifiList::top && y<wifiList::top+wifiList::height && !net::scanning) {
            int index=(wifiList::shown+y-wifiList::top)/wifiList::row;
            if(index>=size() || wifiList::active) return false;
            auto &ap=net::found.items[index];
            selected=ap.ssid;
            if(ap.secured) go(Page::Password);
            else if(physical && !saveWifi("")) note=L("Unable to save.","无法保存");
        }
    } else if(view==Page::Releases && fetchingMore && x>=440 && x<=1223 &&
              y>=feed::top && y<feed::top+feed::height && !feed::moving) {
        // A copy survives insertion/reallocation when the next batch arrives.
        int index=feed::index(y);
        if(index<size()) describe(fw::releases[index]);
    } else if(fw::action!=Action::Idle) {
        if(y>=603 && x>=1055 && (fw::action==Action::Download || fw::action==Action::List || fw::action==Action::Check)) fw::cancel=true;
    } else if(x>=48 && x<370) {
        if(y>=300 && y<370) go(Page::Repo);
        if(y>=385 && y<460) open(Page::Releases,parent);
        if(y>=467 && y<540) go(Page::Files);
    } else if(x>=440 && x<=1223) {
        if(view==Page::Releases) {
            if(y>=108 && y<170 && x>=1055) request(1);
            else if(feed::blocked && fw::more && y>=610 && x>=1050) request(fw::page+1);
            else if(y>=feed::top && y<feed::top+feed::height && !feed::moving) {
                int index=feed::index(y);
                if(index<size()) describe(fw::releases[index]);
            }
        } else if(view==Page::Files) {
            if(y>=610 && x>=1000) scroll(x<1107?-4:4);
            else if(y>=189 && y<593 && (y-189)%101<91 && first+(y-189)/101<size()) {
                picked=fw::local[first+(y-189)/101];go(x>=1080?Page::Remove:Page::Confirm);
            }
        }
    }
    return false;
}
} // namespace setup
