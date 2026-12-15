#pragma once
#include "https.hpp"
#include "release.hpp"
#include "preferences.hpp"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_app_format.h"
#include "mbedtls/sha256.h"
#include "mbedtls/base64.h"
#include <dirent.h>

namespace fw {
using github::Error;
constexpr int limit=0x5e0000;
constexpr const char *dir="/tf/PULSE5/UPDATES";
struct Item {
    string title,tag,url,digest,source,id,version,body;
    int size=0;
    bool preview=false;
};
enum class Action { Idle, List, Download, Index, Remove, Install, Verify, USB, Probe, Check };
struct Result {
    Action action;
    Error error=Error::Ok;
    std::vector<Item> items;
    Item file;
    int page=1;
    bool more=false;
};
struct Job { Action action; Item file; net::Extra options; int page; };
inline QueueHandle_t jobs,done;
inline Action action=Action::Idle;
inline std::atomic<int> percent{0};
// The UI acknowledges only after its final full-screen transfer has ended.
inline std::atomic<bool> installVisible{false};
inline std::atomic<bool> cancel{false};
inline std::vector<Item> local,releases;
inline int page=1;
inline bool more=false;
inline int suggested=-1;
inline int64_t nextCheck=0;
inline unsigned catalogRevision=0;
inline bool hasUpdate(){return suggested>=0 && suggested<int(releases.size());}
inline void clearCatalog() {
    releases.clear();page=1;more=false;suggested=-1;nextCheck=0;++catalogRevision;
}
inline string path(const Item &f,const char *ext) {return string(dir)+"/"+f.id+ext;}
inline bool hex(const string &s,size_t size) {
    return s.size()==size && std::all_of(s.begin(),s.end(),[](unsigned char c){return isxdigit(c);});
}
inline string hexString(const uint8_t *bytes,size_t n) {
    static const char digits[]="0123456789abcdef";
    string text;
    for(size_t i=0;i<n;i++) {text+=digits[bytes[i]>>4];text+=digits[bytes[i]&15];}
    return text;
}
inline bool directory() {
    if(!prefs::card) return false;
    if(!prefs::exists("/tf/PULSE5") && mkdir("/tf/PULSE5",0755)) return false;
    return prefs::exists(dir) || !mkdir(dir,0755);
}
inline bool metadata(Item &f,bool write) {
    const string file=path(f,".JSN");
    bool ok=false;
    if(write) {
        cJSON *json=cJSON_CreateObject();
        cJSON_AddStringToObject(json,"app","Tab5Pulse");
        cJSON_AddStringToObject(json,"tag",f.tag.c_str());
        cJSON_AddStringToObject(json,"version",f.version.c_str());
        cJSON_AddStringToObject(json,"sha256",f.digest.c_str());
        cJSON_AddStringToObject(json,"source",f.source.c_str());
        cJSON_AddNumberToObject(json,"size",f.size);
        char *raw=cJSON_PrintUnformatted(json);
        cJSON_Delete(json);
        if(!raw) return false;
        FILE *out=fopen(file.c_str(),"wb");
        if(out) {
            ok=fwrite(raw,1,strlen(raw),out)==strlen(raw) && !fflush(out) && !fsync(fileno(out));
            if(fclose(out)) ok=false;
        }
        cJSON_free(raw);
        if(!ok) unlink(file.c_str());
    } else {
        FILE *in=fopen(file.c_str(),"rb");
        if(!in) return false;
        char raw[1200]{};
        auto n=fread(raw,1,sizeof(raw),in);
        fclose(in);
        if(!n || n>=sizeof(raw)) return false;
        auto json=cJSON_ParseWithOpts(raw,nullptr,true);
        if(!json) return false;
        f.version=str(json,"version"); f.source=str(json,"source");
        f.tag=str(json,"tag"); f.digest=str(json,"sha256"); f.size=number(json,"size",limit);
        ok=str(json,"app")=="Tab5Pulse" && hex(f.digest,64) && f.size>0 && !f.version.empty();
        cJSON_Delete(json);
    }
    return ok;
}
inline void index(std::vector<Item> &files) {
    if(!prefs::card) return;
    auto folder=opendir(dir);
    if(!folder) return;
    while(auto ent=readdir(folder)) {
        string name=ent->d_name;
        if(name.size()!=12 || !name.ends_with(".JSN") || !hex(name.substr(0,8),8)) continue;
        Item file;file.id=name.substr(0,8);
        if(metadata(file,false) && prefs::exists(path(file,".BIN").c_str())) files.push_back(file);
    }
    closedir(folder);
    std::reverse(files.begin(),files.end());
}
struct Hash {
    mbedtls_sha256_context ctx;
    Hash(){mbedtls_sha256_init(&ctx);mbedtls_sha256_starts(&ctx,0);}
    ~Hash(){mbedtls_sha256_free(&ctx);}
    void add(const void *p,size_t n){mbedtls_sha256_update(&ctx,static_cast<const uint8_t*>(p),n);}
    void finish(uint8_t *out){mbedtls_sha256_finish(&ctx,out);}
};
inline Error verify(Item &file,const char *ext) {
    auto f=fopen(path(file,ext).c_str(),"rb");
    if(!f) return Error::Card;
    esp_image_header_t head{};
    esp_app_desc_t desc{};
    bool header=fread(&head,1,sizeof(head),f)==sizeof(head) && head.magic==ESP_IMAGE_HEADER_MAGIC &&
        head.chip_id==ESP_CHIP_ID_ESP32P4 && head.hash_appended==1 &&
        !fseek(f,sizeof(esp_image_segment_header_t),SEEK_CUR) && fread(&desc,1,sizeof(desc),f)==sizeof(desc) &&
        desc.magic_word==ESP_APP_DESC_MAGIC_WORD && !strncmp(desc.project_name,"tab5_pulse",sizeof(desc.project_name)) &&
        desc.version[0] && memchr(desc.version,0,sizeof(desc.version));
    if(!header || file.size<512 || file.size>limit) {fclose(f);return Error::Image;}
    esp_chip_info_t chip{};
    esp_chip_info(&chip);
    if(head.min_chip_rev_full>chip.revision || (head.max_chip_rev_full && head.max_chip_rev_full<chip.revision)) {fclose(f);return Error::Image;}
    file.version=desc.version;
    rewind(f);
    Hash hash,full;
    uint8_t buf[4096],actual[32],trailer[32];
    for(int left=file.size-32;left>0;) {
        int n=std::min(left,int(sizeof(buf)));
        if(fread(buf,1,n,f)!=n || cancel) {fclose(f);return cancel?Error::Cancel:Error::Card;}
        hash.add(buf,n);full.add(buf,n);left-=n;
    }
    bool complete=fread(trailer,1,32,f)==32 && fgetc(f)==EOF && feof(f);
    fclose(f);
    hash.finish(actual);
    if(!complete || memcmp(actual,trailer,32)) return Error::Hash;
    // The GitHub/USB digest covers the entire file including its IDF hash.
    full.add(trailer,32);
    full.finish(actual);
    string digest=hexString(actual,32);
    if(!file.digest.empty() && strcasecmp(file.digest.c_str(),digest.c_str())) return Error::Hash;
    file.digest=digest;
    return Error::Ok;
}
inline FILE *begin(Item &f) {
    if(!directory()) return nullptr;
    for(int attempt=0;attempt<8;attempt++) {
        char name[9];
        snprintf(name,sizeof(name),"%08X",unsigned(esp_random()));
        f.id=name;
        if(!prefs::exists(path(f,".TMP").c_str()) && !prefs::exists(path(f,".JSN").c_str()) &&
           !prefs::exists(path(f,".BIN").c_str())) return fopen(path(f,".TMP").c_str(),"wb");
    }
    return nullptr;
}
inline bool finish(FILE *out) {
    bool ok=!fflush(out) && !fsync(fileno(out));
    return fclose(out)==0 && ok;
}
inline Error publish(Item &file) {
    auto temp=path(file,".TMP"),dest=path(file,".BIN");
    auto err=verify(file,".TMP");
    if(cancel) err=Error::Cancel;
    if(err==Error::Ok) {
        if(rename(temp.c_str(),dest.c_str())) err=Error::Card;
        else if(!metadata(file,true)) { unlink(dest.c_str());err=Error::Card; }
    }
    if(err!=Error::Ok) unlink(temp.c_str());
    return err;
}
inline Error install(Item file) {
    auto valid=verify(file,".BIN");
    if(valid!=Error::Ok) return valid;
    for(int n=0;!installVisible && n<500;n++) vTaskDelay(pdMS_TO_TICKS(10));
    if(!installVisible) return Error::Busy;
    auto part=esp_ota_get_next_update_partition(nullptr);
    if(!part || file.size>part->size || part==esp_ota_get_running_partition()) return Error::Write;
    FILE *stream=fopen(path(file,".BIN").c_str(),"rb");
    if(!stream) return Error::Card;
    esp_ota_handle_t handle;
    if(esp_ota_begin(part,OTA_WITH_SEQUENTIAL_WRITES,&handle)!=ESP_OK) {fclose(stream);return Error::Write;}
    uint8_t buffer[4096],actual[32];
    Hash hash;
    for(int pos=0;pos<file.size;) {
        int n=std::min(int(sizeof(buffer)),file.size-pos);
        if(fread(buffer,1,n,stream)!=n || esp_ota_write(handle,buffer,n)!=ESP_OK) {
            fclose(stream); esp_ota_abort(handle); return Error::Write;
        }
        hash.add(buffer,n);
        pos+=n; percent=pos*99/file.size;
        // Let idle, touch and progress processing run between sector writes.
        if(pos%32768==0) vTaskDelay(1);
    }
    fclose(stream);
    hash.finish(actual);
    if(hexString(actual,32)!=file.digest) {esp_ota_abort(handle);return Error::Hash;}
    if(esp_ota_end(handle)!=ESP_OK || esp_ota_set_boot_partition(part)!=ESP_OK) return Error::Write;
    percent=100;
    return Error::Ok;
}
inline Error parse(const char *raw,const string &repo,Result &r) {
    auto root=cJSON_ParseWithOpts(raw,nullptr,true);
    if(!cJSON_IsArray(root)) {cJSON_Delete(root);return Error::Format;}
    const cJSON *release,*asset;
    cJSON_ArrayForEach(release,root) {
        if(cJSON_IsTrue(field(release,"draft"))) continue;
        Item f;
        f.source=repo;f.tag=str(release,"tag_name");f.title=release::clip(str(release,"name"),256);
        f.body=release::clip(str(release,"body"),4096);
        if(f.tag.empty()) continue;
        if(f.title.empty()) f.title=f.tag;
        f.preview=cJSON_IsTrue(field(release,"prerelease"));
        cJSON_ArrayForEach(asset,field(release,"assets")) {
            auto name=str(asset,"name");
            if(name!="tab5_pulse.bin" && name!="tab5-pulse-p4-v1.bin") continue;
            auto digest=str(asset,"digest");
            if(!digest.empty() && (!digest.starts_with("sha256:") || !hex(digest.substr(7),64))) continue;
            auto url=str(asset,"browser_download_url");
            if(!url.starts_with("https://github.com/") || !github::clean(url) || url.size()>2048) continue;
            f.size=number(asset,"size",limit);
            if(f.size<512) continue;
            f.digest=digest.empty()?"":digest.substr(7); f.url=url; break;
        }
        r.items.push_back(std::move(f));
    }
    cJSON_Delete(root);
    return Error::Ok;
}
inline Error list(const Job &job,Result &r) {
    string repo=github::repository(job.options.repo);
    if(repo.empty()) return Error::Format;
    constexpr int cap=1536*1024;
    // Keep room for cJSON, notes and the UI when browsing a very large repo.
    if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<4*1024*1024) return Error::TooLarge;
    std::unique_ptr<char,decltype(&free)> raw(static_cast<char*>(heap_caps_malloc(cap+1,MALLOC_CAP_SPIRAM)),free);
    if(!raw) return Error::TooLarge;
    int pos=0;
    char suffix[64];
    snprintf(suffix,sizeof(suffix),"/releases?per_page=20&page=%d",job.page);
    Error e=github::get("https://api.github.com/repos/"+repo+suffix,job.options,cap,[&](const void *p,int n) {
        memcpy(raw.get()+pos,p,n);pos+=n;return Error::Ok;
    },r.more,cancel);
    if(e!=Error::Ok) return e;
    raw.get()[pos]=0;
    return parse(raw.get(),repo,r);
}
inline Error download(Item &file,const net::Extra &opt) {
    FILE *out=begin(file);
    if(!out) return Error::Card;
    int pos=0;bool ignored=false;
    Error err=github::get(file.url,opt,file.size,[&](const void *p,int n) {
        if(fwrite(p,1,n,out)!=n) return Error::Card;
        pos+=n; percent=pos*100/file.size;
        return Error::Ok;
    },ignored,cancel);
    if(!finish(out)) err=Error::Card;
    if(err==Error::Ok && pos==file.size) return publish(file);
    unlink(path(file,".TMP").c_str());
    return err==Error::Ok?Error::Hash:err;
}
inline void worker(void*) {
    for(;;) {
        Job *job=nullptr;
        xQueueReceive(jobs,&job,portMAX_DELAY);
        auto result=new Result{};
        auto &r=*result;
        r.action=job->action;r.file=job->file;r.page=job->page;
        switch(job->action) {
            case Action::Probe:
            case Action::Check:
            case Action::List:r.error=list(*job,r);break;
            case Action::Download:r.error=download(r.file,job->options);break;
            case Action::Verify:r.error=publish(r.file);break;
            case Action::Install:r.error=install(r.file);break;
            case Action::Remove:
                if(!hex(r.file.id,8) || !metadata(r.file,false) || unlink(path(r.file,".BIN").c_str()) ||
                    unlink(path(r.file,".JSN").c_str())) r.error=Error::Card;
                break;
            default:break;
        }
        if(r.action!=Action::Check && r.action!=Action::Probe && r.action!=Action::List && r.action!=Action::Install) index(r.items);
        delete job;
        xQueueSend(done,&result,portMAX_DELAY);
    }
}
inline bool run(Action request,const Item &file={},int number=1,const char *repo=nullptr) {
    if(action!=Action::Idle || !jobs) return false;
    if(request==Action::Install) installVisible=false;
    auto j=new Job{request,file,net::extra,number};
    if(repo && request==Action::Probe) snprintf(j->options.repo,sizeof(j->options.repo),"%s",repo);
    cancel=false;percent=0;action=request;
    if(xQueueSend(jobs,&j,0)) return true;
    delete j;action=Action::Idle;return false;
}
inline void start() {
    jobs=xQueueCreate(1,sizeof(Job*));done=xQueueCreate(1,sizeof(Result*));
    if(!jobs || !done || xTaskCreate(worker,"pulse-release",24576,nullptr,2,nullptr)!=pdPASS) {jobs=nullptr;return;}
    run(Action::Index);
}
inline Result *receive() {
    Result *r=nullptr;
    if(!done || !xQueueReceive(done,&r,0)) return nullptr;
    action=Action::Idle;
    if(r->action==Action::List || r->action==Action::Check) {
        if(r->page==1) nextCheck=net::ms()+(r->error==Error::Ok?6*3600000:15*60000);
        if(r->error==Error::Ok) {
            auto count=releases.size();
            release::merge(releases,r->items,r->page==1);
            page=r->page;
            more=r->more && (page==1 || releases.size()>count);
            suggested=release::suggested(releases,esp_app_get_description()->version);
            ++catalogRevision;
        }
    } else if(r->action!=Action::Install && r->action!=Action::Probe) local.swap(r->items);
    return r;
}
inline FILE *usbFile=nullptr;
inline Item usbItem;
inline int usbOffset=0;
inline int64_t heartbeat=0;
inline void abortUSB() {
    if(usbFile) {fclose(usbFile);usbFile=nullptr;unlink(path(usbItem,".TMP").c_str());}
    action=Action::Idle;
}
inline string usb(const string &cmd,const cJSON *payload) {
    if(cmd=="fw-begin") {
        if(action!=Action::Idle || !jobs) return "BUSY";
        usbItem={};
        usbItem.source="USB";
        usbItem.size=number(payload,"size",limit);
        usbItem.digest=str(payload,"sha256");
        if(!hex(usbItem.digest,64) || usbItem.size<512) return "INVALID";
        usbFile=begin(usbItem);
        if(!usbFile) return "CARD";
        action=Action::USB;usbOffset=0;percent=0;heartbeat=net::ms();
        return "NEXT 0";
    }
    if(action!=Action::USB || !usbFile) return "NO_TRANSFER";
    if(cmd=="fw-end" && usbOffset==usbItem.size) {
        auto ok=finish(usbFile);usbFile=nullptr;action=Action::Idle;
        if(!ok || !run(Action::Verify,usbItem)) {unlink(path(usbItem,".TMP").c_str());return "CARD";}
        return "VERIFY";
    }
    if(cmd!="fw-data" || number(payload,"offset",limit)!=usbOffset) {abortUSB();return "ORDER";}
    auto text=str(payload,"data");
    static auto buf=static_cast<uint8_t*>(heap_caps_malloc(8192,MALLOC_CAP_SPIRAM));
    size_t n=0;
    if(!buf || mbedtls_base64_decode(buf,8192,&n,reinterpret_cast<const uint8_t*>(text.data()),text.size()) ||
        !n || usbOffset+n>usbItem.size || fwrite(buf,1,n,usbFile)!=n) {abortUSB();return "DATA";}
    usbOffset+=n;heartbeat=net::ms();percent=usbOffset*100/usbItem.size;
    char response[40];snprintf(response,sizeof(response),"NEXT %d",usbOffset);return response;
}
} // namespace fw
