#pragma once
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include <cstdint>

namespace release {
using std::string;
using std::string_view;
using Version=std::array<uint32_t,3>;

// Only a stable vMAJOR.MINOR.PATCH (or bare version) can raise an alert.
// Unknown tags and prereleases remain available for manual installation.
inline constexpr bool parse(string_view tag,Version &out) {
    if(!tag.empty() && (tag.front()=='v' || tag.front()=='V')) tag.remove_prefix(1);
    for(int i=0;i<3;i++) {
        unsigned digits=0;
        uint32_t n=0;
        while(!tag.empty() && tag.front()>='0' && tag.front()<='9') {
            if(++digits>9 || (digits>1 && !n)) return false;
            n=10*n+unsigned(tag.front()-'0');
            tag.remove_prefix(1);
        }
        if(!digits) return false;
        out[i]=n;
        if(i<2) {
            if(tag.empty() || tag.front()!='.') return false;
            tag.remove_prefix(1);
        }
    }
    if(tag.empty()) return true;
    if(tag.front()!='+' || tag.size()<2) return false;
    tag.remove_prefix(1);
    return tag.front()!='.' && tag.back()!='.' && tag.find("..")==string_view::npos &&
        tag.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.-")==string_view::npos;
}

template<class Items>
constexpr int suggested(const Items &rows,string_view installed) {
    Version best{},v{};
    if(!parse(installed,best)) return -1;
    int index=-1;
    for(size_t i=0;i<rows.size();++i) {
        auto &r=rows[i];
        if(!r.preview && !r.url.empty() && parse(r.tag,v) && v>best) {
            best=v;index=int(i);
        }
    }
    return index;
}

template<class Items>
constexpr void merge(Items &rows,Items &batch,bool replace) {
    if(replace) rows.clear();
    for(auto &item:batch) {
        if(std::none_of(rows.begin(),rows.end(),[&](const auto &r){return r.tag==item.tag;}))
            rows.emplace_back(std::move(item));
    }
}

inline constexpr string clip(const string &s,size_t cap) {
    if(s.size()<=cap) return s;
    while(cap && (static_cast<unsigned char>(s[cap])&0xc0)==0x80) --cap;
    return s.substr(0,cap)+"...";
}

// Untrusted Markdown is only shown as text. Recognize our bilingual release
// template, while preserving unsectioned notes from other maintainers.
inline constexpr string notes(const string &body,bool chinese) {
    string common,en,zh;
    string *dest=&common;
    for(size_t pos=0;pos<body.size();) {
        auto end=body.find('\n',pos);
        string s=body.substr(pos,end-pos);
        pos=end==string::npos?body.size():end+1;
        for(char &c:s) if(static_cast<unsigned char>(c)<32) c=' ';
        auto a=s.find_first_not_of(' ');
        if(a==string::npos) continue;
        s=s.substr(a,s.find_last_not_of(' ')-a+1);
        if(s=="## English" || s=="## EN") {dest=&en;continue;}
        if(s=="## 中文" || s=="## ZH") {dest=&zh;continue;}
        if(s.rfind("<!--",0)==0 || s.rfind("![",0)==0) continue;
        auto first=s.find_first_not_of("# ");
        if(first==string::npos) continue;
        s.erase(0,first);
        if(s.rfind("* ",0)==0) s[0]='-';
        s.erase(std::remove(s.begin(),s.end(),char(96)),s.end());
        for(size_t i=0;(i=s.find("**",i))!=string::npos;) s.erase(i,2);
        if(s.empty()) continue;
        if(!dest->empty()) *dest+='\n';
        *dest+=s;
    }
    if(!en.empty() || !zh.empty()) return (chinese && !zh.empty()) || en.empty()?zh:en;
    return common;
}

inline constexpr int lastOffset(int count){return std::max(0,count-4);}
inline constexpr int position(int index,int count){return std::clamp(index,0,lastOffset(count));}
inline constexpr bool needMore(int first,int count,bool more) {return more && first+7>=count;}
} // namespace release
