#pragma once
#include "status.hpp"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "nvs.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <sys/stat.h>
#include <unistd.h>

namespace prefs {
struct Settings {
    int theme=0;
    int brightness=175;
    bool wifiFirst=false;
    bool animate=true;
    bool chinese=false;
};
inline Settings current;
inline constexpr const char *themes[]={"mint","ocean","amber","paper"};
inline constexpr const char *path="/tf/PULSE5/VIEW.CFG";
inline constexpr const char *tmp="/tf/PULSE5/VIEW.NEW";
inline constexpr const char *backup="/tf/PULSE5/VIEW.BAK";
inline sdmmc_card_t *card=nullptr;
inline int64_t pending=0;
inline bool fileLoaded=false,protectedFile=false,failed=false,saving=false;
inline QueueHandle_t jobs=nullptr,results=nullptr;
inline esp_err_t mountResult=ESP_FAIL;
inline uint64_t cardBytes=0;
inline bool mount() {
    sd_pwr_ctrl_ldo_config_t supply{};
    supply.ldo_chan_id=4;
    static sd_pwr_ctrl_handle_t power=nullptr;
    mountResult=sd_pwr_ctrl_new_on_chip_ldo(&supply,&power);
    if(mountResult!=ESP_OK) return false;
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    host.slot=SDMMC_HOST_SLOT_0;
    host.max_freq_khz=SDMMC_FREQ_DEFAULT;
    host.pwr_ctrl_handle=power;
    sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width=4;
    slot.clk=GPIO_NUM_43; slot.cmd=GPIO_NUM_44;
    slot.d0=GPIO_NUM_39; slot.d1=GPIO_NUM_40;
    slot.d2=GPIO_NUM_41; slot.d3=GPIO_NUM_42;
    slot.flags|=SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    esp_vfs_fat_sdmmc_mount_config_t opt{};
    opt.format_if_mount_failed=false;
    opt.max_files=3;
    mountResult=esp_vfs_fat_sdmmc_mount("/tf",&host,&slot,&opt,&card);
    if(mountResult!=ESP_OK) { card=nullptr; return false; }
    cardBytes=uint64_t(card->csd.capacity)*card->csd.sector_size;
    return true;
}
inline bool parse(const char *raw,Settings &out) {
    cJSON *obj=cJSON_ParseWithOpts(raw,nullptr,true);
    if(!obj) return false;
    const auto index=std::find(std::begin(themes),std::end(themes),str(obj,"theme"));
    auto b=number(obj,"brightness",255);
    auto source=str(obj,"source");
    bool valid=number(obj,"version")==1 && str(obj,"app")=="Tab5Pulse" &&
        index!=std::end(themes) && b>=20 && b==int(b) && (source=="usb" || source=="wifi")
        && cJSON_IsBool(field(obj,"animate"));
    if(valid) out={int(index-themes),int(b),source=="wifi",bool(cJSON_IsTrue(field(obj,"animate"))),str(obj,"lang")=="zh"};
    cJSON_Delete(obj);
    return valid;
}
inline bool readFile(const char *name,Settings &out) {
    FILE *f=fopen(name,"rb");
    if(!f) return false;
    char bytes[512]{};
    size_t n=fread(bytes,1,sizeof(bytes),f);
    bool ok=n>0 && n<sizeof(bytes) && feof(f) && !memchr(bytes,0,n);
    fclose(f);
    return ok && parse(bytes,out);
}
inline bool exists(const char *name) {
    struct stat info{};
    return stat(name,&info)==0;
}
inline void load() {
    nvs_handle_t handle;
    if(nvs_open("pulse_v1",NVS_READONLY,&handle)==ESP_OK) {
        char raw[512]; size_t size=sizeof(raw);
        if(nvs_get_str(handle,"view",raw,&size)==ESP_OK) parse(raw,current);
        nvs_close(handle);
    }
    if(!mount()) return;
    // Read only our own small file. Unknown files at any reserved path are preserved.
    Settings check;
    for(auto file:{path,tmp,backup}) {
        if(exists(file) && !readFile(file,check)) { protectedFile=true; return; }
    }
    fileLoaded=readFile(path,current) || readFile(tmp,current) || readFile(backup,current);
}
inline void changed() { pending=esp_timer_get_time()+900000; }
inline bool saveFile(const char *raw,const Settings &value) {
    if(protectedFile || !card) return false;
    if(!exists("/tf/PULSE5") && mkdir("/tf/PULSE5",0755)) return false;
    Settings check;
    for(auto file:{path,tmp,backup}) if(exists(file) && !readFile(file,check)) return false;
    if(exists(tmp) && unlink(tmp)) return false;
    FILE *f=fopen(tmp,"wb");
    if(!f) return false;
    bool ok=fwrite(raw,1,strlen(raw),f)==strlen(raw) && fflush(f)==0 && fsync(fileno(f))==0;
    if(fclose(f)!=0 || !ok || !readFile(tmp,check)) return false;
    if(exists(path)) {
        if(exists(backup) && unlink(backup)) return false;
        if(rename(path,backup)) return false;
    }
    if(rename(tmp,path)) return false;
    return readFile(path,check) && check.theme==value.theme && check.brightness==value.brightness
        && check.wifiFirst==value.wifiFirst && check.animate==value.animate && check.chinese==value.chinese;
}
struct Result { bool file, error; };
inline Result save(const Settings &value) {
    char raw[224];
    snprintf(raw,sizeof(raw),"{\"app\":\"Tab5Pulse\",\"version\":1,\"theme\":\"%s\",\"brightness\":%d,\"source\":\"%s\",\"animate\":%s,\"lang\":\"%s\"}\n",
        themes[value.theme],value.brightness,value.wifiFirst?"wifi":"usb",value.animate?"true":"false",value.chinese?"zh":"en");
    const bool writeCard=card && !protectedFile;
    const bool written=writeCard && saveFile(raw,value);
    nvs_handle_t handle;
    bool saved=false;
    if(nvs_open("pulse_v1",NVS_READWRITE,&handle)==ESP_OK) {
        saved=nvs_set_str(handle,"view",raw)==ESP_OK && nvs_commit(handle)==ESP_OK;
        nvs_close(handle);
    }
    return {written,!written && (writeCard || !saved)};
}
inline void writer(void*) {
    Settings value;
    for(;;) {
        xQueueReceive(jobs,&value,portMAX_DELAY);
        Result result=save(value);
        xQueueOverwrite(results,&result);
    }
}
inline void start() {
    jobs=xQueueCreate(1,sizeof(Settings));
    results=xQueueCreate(1,sizeof(Result));
    if(!jobs || !results || xTaskCreate(writer,"pulse-save",8192,nullptr,1,nullptr)!=pdPASS) {
        jobs=nullptr;
        failed=true;
        return;
    }
    if(card && !fileLoaded && !protectedFile) changed();
}
// The UI owns current and all status flags. Only the worker touches the card
// after boot. A second edit during a write is sent after that write finishes.
inline bool commit() {
    Result result;
    bool update=false;
    if(saving && xQueueReceive(results,&result,0)) {
        fileLoaded=result.file;
        failed=result.error;
        saving=false;
        update=true;
    }
    if(!saving && pending && esp_timer_get_time()>=pending) {
        pending=0;
        if(jobs) { xQueueOverwrite(jobs,&current); saving=true; }
        else update=true;
    }
    return update;
}
} // namespace prefs
inline const char *L(const char *en,const char *zh){return prefs::current.chinese?zh:en;}
