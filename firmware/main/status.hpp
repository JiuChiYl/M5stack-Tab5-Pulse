#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "cJSON.h"

using std::string;

struct Card {
    int id;
    string name;
    float util, used, total, temp, watts;
    bool operator==(const Card &) const = default;
};
struct Model {
    string name, source, state;
    float vram, requests;
    bool operator==(const Model &) const = default;
};
struct Snapshot {
    string host, platform, time, cpuName, iface;
    int seq = 0, uptime = 0, threads = 0, gpuCount = -1, modelCount = -1;
    float cpu = -1, used = -1, total = -1, rx = -1, tx = -1, systemW = -1, cpuW = -1;
    std::vector<Card> cards;
    std::vector<Model> models;
    float gpuPower() const {
        if (cards.empty() || gpuCount != int(cards.size())) return -1;
        float sum = 0;
        for (auto &card : cards) {
            if (card.watts < 0) return -1;
            sum += card.watts;
        }
        return sum;
    }
};
inline const cJSON *field(const cJSON *obj, const char *key) {
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}
inline string str(const cJSON *obj, const char *key) {
    auto value = field(obj, key);
    return cJSON_IsString(value) ? value->valuestring : "";
}
inline float number(const cJSON *obj, const char *key, double maximum = 1e14) {
    auto item = field(obj, key);
    if (!cJSON_IsNumber(item) || !(item->valuedouble >= 0 && item->valuedouble <= maximum)) return -1;
    return item->valuedouble;
}
inline bool decode(const cJSON *root, Snapshot &s) {
    auto cpu = field(root, "cpu"), ram = field(root, "ram"), net = field(root, "net");
    if (number(root, "v") != 1 || !cJSON_IsObject(cpu) || !cJSON_IsObject(ram) ||
        !cJSON_IsObject(net) || str(root, "host").empty() || number(root, "seq", 1e9) < 0) return false;
    s.host = str(root, "host");
    s.platform = str(root, "platform");
    s.time = str(root, "time");
    s.seq = number(root, "seq", 1e9);
    s.uptime = number(root, "uptime", 1e9);
    s.threads = number(cpu, "threads", 1e6);
    s.cpu = number(cpu, "load", 100);
    s.cpuName = str(cpu, "name");
    s.used = number(ram, "used");
    s.total = number(ram, "total");
    s.rx = number(net, "rx");
    s.tx = number(net, "tx");
    s.iface = str(net, "iface");
    s.systemW = number(field(root, "power"), "system");
    s.cpuW = number(field(root, "power"), "cpu");
    s.gpuCount = number(root, "gpuCount", 1e6);
    s.modelCount = number(root, "modelCount", 1e6);
    const cJSON *item;
    cJSON_ArrayForEach(item, field(root, "gpus")) {
        if (s.cards.size() >= 16) break;
        s.cards.push_back({int(number(item, "id", 1e6)), str(item, "name"), number(item, "util", 100),
            number(item, "used"), number(item, "total"), number(item, "temp"), number(item, "watts")});
    }
    cJSON_ArrayForEach(item, field(root, "models")) {
        if (s.models.size() >= 16) break;
        s.models.push_back({str(item, "name"), str(item, "source"), str(item, "state"),
            number(item, "vram"), number(item, "requests")});
    }
    return true;
}

struct Connection {
    bool configured = false, wifi = false, online = false, usb = false;
    int http = 0, age = 0, step = 0, err = 0, reason = 0;
    string endpoint, ip;
};
