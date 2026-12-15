#pragma once
#include "network.hpp"
#include "esp_crt_bundle.h"
#include "esp_random.h"
#include "mbedtls/ssl.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include <memory>
#include <ctime>
#include <cctype>

// A tunnel carries end-to-end TLS to GitHub. Local telemetry never uses it.
// Each request has a separate TCP connection. No cookies or API tokens.
namespace github {
enum class Error { Ok, Offline, Clock, Proxy, Connect, TLS, HTTP, Rate, Missing, Format, TooLarge, Cancel, Card, Hash, Image, Write, Busy };
inline bool clean(const string &s) {
    return !s.empty() && std::all_of(s.begin(),s.end(),[](unsigned char c){return c>32 && c<127;});
}
inline string repository(string s) {
    const string prefix="https://github.com/";
    if(s.rfind(prefix,0)==0) s.erase(0,prefix.size());
    if(s.ends_with('/')) s.pop_back();
    if(s.ends_with(".git")) s.resize(s.size()-4);
    size_t p=s.find('/');
    if(!p || p>39 || p==string::npos || p+1>=s.size() || s.size()-p>101 || s.find('/',p+1)!=string::npos) return "";
    for(size_t i=0;i<s.size();i++) {
        unsigned char c=s[i];
        if(i==p || isalnum(c) || c=='-' || (i>p && (c=='.'||c=='_'))) continue;
        return "";
    }
    return s.substr(p+1)=="." || s.substr(p+1)==".." ? "" : s;
}
inline bool split(const string &url,string &host,string &path) {
    if(!url.starts_with("https://") || !clean(url) || url.size()>8192) return false;
    auto pos=url.find('/',8);
    if(pos==string::npos) return false;
    host=url.substr(8,pos-8);
    path=url.substr(pos);
    if(host.empty() || host.size()>253 || host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-")!=string::npos) return false;
    return host=="api.github.com" || host=="github.com" || host.ends_with(".githubusercontent.com");
}
struct Stream {
    int fd=-1;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config cfg;
    uint8_t buf[4096];
    int offset=0,count=0;
    Stream() {mbedtls_ssl_init(&ssl);mbedtls_ssl_config_init(&cfg);}
    ~Stream() {
        mbedtls_ssl_free(&ssl);mbedtls_ssl_config_free(&cfg);
        if(fd>=0) close(fd);
    }
    static int rng(void*,unsigned char *out,size_t n) {esp_fill_random(out,n);return 0;}
    static int tx(void *ctx,const unsigned char *b,size_t n) {
        auto self=static_cast<Stream*>(ctx);
        int sent=send(self->fd,b,n,0);
        return sent<0?MBEDTLS_ERR_SSL_INTERNAL_ERROR:sent;
    }
    static int rx(void *ctx,unsigned char *b,size_t n) {
        auto self=static_cast<Stream*>(ctx);
        int got=recv(self->fd,b,n,0);
        return got<0?MBEDTLS_ERR_SSL_TIMEOUT:got;
    }
    bool tcp(const char *host,int port) {
        addrinfo hints{},*result=nullptr;
        hints.ai_family=AF_INET;hints.ai_socktype=SOCK_STREAM;
        if(getaddrinfo(host,nullptr,&hints,&result) || !result) return false;
        auto dst=*reinterpret_cast<sockaddr_in*>(result->ai_addr);
        freeaddrinfo(result);
        dst.sin_port=htons(port);
        fd=socket(AF_INET,SOCK_STREAM,0);
        if(fd<0) return false;
        timeval timeout{10,0};
        setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
        return connect(fd,reinterpret_cast<sockaddr*>(&dst),sizeof(dst))==0;
    }
    bool transfer(bool write,void *bytes,int n) {
        auto p=static_cast<uint8_t*>(bytes);
        while(n>0) {
            int step=write?tx(this,p,n):rx(this,p,n);
            if(step<=0) return false;
            p+=step;n-=step;
        }
        return true;
    }
    bool tunnel(const string &host,uint8_t mode) {
        if(mode==1) {
            auto line="CONNECT "+host+":443 HTTP/1.1\r\nHost: "+host+":443\r\n\r\n";
            if(!transfer(true,line.data(),line.size())) return false;
            string text;
            char ch;
            while(text.size()<4096 && transfer(false,&ch,1)) {
                text+=ch;
                if(text.ends_with("\r\n\r\n"))
                    return text.starts_with("HTTP/1.") && text.substr(8,5)==" 200 ";
            }
            return false;
        }
        uint8_t b[272]={5,1,0};
        if(!transfer(true,b,3)||!transfer(false,b,2)||b[0]!=5||b[1]!=0) return false;
        b[0]=5;b[1]=1;b[2]=0;b[3]=3;b[4]=host.size();
        memcpy(b+5,host.data(),host.size());
        b[5+host.size()]=1;b[6+host.size()]=187;
        if(!transfer(true,b,7+host.size())||!transfer(false,b,4)||b[0]!=5||b[1]) return false;
        int len=b[3]==1?4:b[3]==4?16:0;
        if(b[3]==3 && transfer(false,b,1)) len=b[0];
        return len && transfer(false,b,len+2);
    }
    Error open(const string &host,const net::Extra &opt) {
        if(opt.mode) {
            if(!tcp(opt.proxy,opt.port) || !tunnel(host,opt.mode)) return Error::Proxy;
        } else if(!tcp(host.c_str(),443)) return Error::Connect;
        if(mbedtls_ssl_config_defaults(&cfg,MBEDTLS_SSL_IS_CLIENT,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT))
            return Error::TLS;
        mbedtls_ssl_conf_rng(&cfg,rng,nullptr);
        mbedtls_ssl_conf_authmode(&cfg,MBEDTLS_SSL_VERIFY_REQUIRED);
        if(esp_crt_bundle_attach(&cfg)!=ESP_OK || mbedtls_ssl_setup(&ssl,&cfg) ||
            mbedtls_ssl_set_hostname(&ssl,host.c_str())) return Error::TLS;
        mbedtls_ssl_set_bio(&ssl,this,tx,rx,nullptr);
        int r;
        do { r=mbedtls_ssl_handshake(&ssl); } while(r==MBEDTLS_ERR_SSL_WANT_READ || r==MBEDTLS_ERR_SSL_WANT_WRITE);
        return r || mbedtls_ssl_get_verify_result(&ssl)?Error::TLS:Error::Ok;
    }
    bool sendText(const string &request) {
        size_t p=0;
        while(p<request.size()) {
            int r=mbedtls_ssl_write(&ssl,reinterpret_cast<const unsigned char*>(request.data()+p),request.size()-p);
            if(r<=0) return false;
            p+=r;
        }
        return true;
    }
    bool fill() {
        if(offset<count) return true;
        offset=0;
        do {count=mbedtls_ssl_read(&ssl,buf,sizeof(buf));} while(count==MBEDTLS_ERR_SSL_WANT_READ || count==MBEDTLS_ERR_SSL_WANT_WRITE);
        return count>0;
    }
    bool line(string &s) {
        s.clear();
        while(s.size()<8192 && fill()) {
            char c=buf[offset++];
            if(c=='\n') return true;
            if(c!='\r') s+=c;
        }
        return false;
    }
};
inline int64_t digits(const string &value,int base) {
    if(value.empty() || !isxdigit((unsigned char)value[0])) return -1;
    char *end=nullptr;
    auto n=strtoll(value.c_str(),&end,base);
    return *end || n<0?-1:n;
}
template<class Write>
Error get(string url,const net::Extra &cfg,int limit,Write write,bool &more,const std::atomic<bool> &cancel) {
    more=false;
    if(!net::address) return Error::Offline;
    for(int i=0;!pulseClock::ready() && i<180;++i) {
        if(cancel) return Error::Cancel;
        if(!net::address) return Error::Offline;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if(cancel) return Error::Cancel;
    if(!pulseClock::ready()) return Error::Clock;
    for(int hop=0;hop<5;hop++) {
        if(cancel) return Error::Cancel;
        string host,path;
        if(!split(url,host,path)) return Error::Format;
        auto io=std::make_unique<Stream>();
        Error err=io->open(host,cfg);
        if(err!=Error::Ok) return err;
        const string accept=host=="api.github.com"?"application/vnd.github+json":"application/octet-stream";
        if(!io->sendText("GET "+path+" HTTP/1.1\r\nHost: "+host+"\r\nUser-Agent: Tab5Pulse/2\r\nAccept: "+accept+
             "\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n")) return Error::HTTP;
        string line,location;
        if(!io->line(line) || !line.starts_with("HTTP/1.") || line.size()<12) return Error::HTTP;
        int status=atoi(line.c_str()+9);
        int64_t length=-1;
        bool chunks=false;
        for(int i=0;;i++) {
            if(i>128 || !io->line(line)) return Error::HTTP;
            if(line.empty()) break;
            auto p=line.find(':');
            if(p==string::npos) continue;
            string name=line.substr(0,p);
            for(char &c:name) c=tolower((unsigned char)c);
            p=line.find_first_not_of(" \t",p+1);
            if(p==string::npos) continue;
            auto v=line.substr(p);
            if(name=="location") location=v;
            if(name=="transfer-encoding" && !strcasecmp(v.c_str(),"chunked")) chunks=true;
            if(name=="content-length") length=digits(v,10);
            if(name=="link") more=v.find("rel=\"next\"")!=string::npos;
        }
        if(status==301 || status==302 || status==307 || status==308) {url=location;continue;}
        if(status==403 || status==429) return Error::Rate;
        if(status==404) return Error::Missing;
        if(status!=200 || (!chunks && length<0)) return Error::HTTP;
        int received=0;
        do {
            if(chunks) {
                if(!io->line(line)) return Error::HTTP;
                length=digits(line.substr(0,line.find(';')),16);
                if(length<0) return Error::HTTP;
                if(!length) break;
            }
            if(length>limit-received) return Error::TooLarge;
            while(length>0) {
                if(cancel) return Error::Cancel;
                if(!io->fill()) return Error::HTTP;
                int take=std::min<int>(length,io->count-io->offset);
                err=write(io->buf+io->offset,take);
                if(err!=Error::Ok) return err;
                io->offset+=take; received+=take; length-=take;
            }
            if(chunks && (!io->line(line)||!line.empty())) return Error::HTTP;
        } while(chunks);
        return received?Error::Ok:Error::HTTP;
    }
    return Error::HTTP;
}
} // namespace github
