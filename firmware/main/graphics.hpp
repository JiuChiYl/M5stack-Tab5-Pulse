#pragma once
#include <M5Unified.h>
#include <array>
#include <cstdarg>
#include "status.hpp"

extern const uint8_t fontData[] asm("_binary_fonts_bin_start");

namespace ui {
using Color = uint32_t;
struct Palette {
    Color bg,panel,stroke,track,white,sub,faint,mint,blue,violet,gold,pink;
};
inline constexpr Palette palettes[]={
    {0x090F19,0x131D2B,0x223144,0x27374A,0xF0F6FF,0x9CB0C8,0x7992AE,0x5FE5BD,0x61BBFF,0xB49AFF,0xFFC66B,0xFF8E95},
    {0x08132C,0x10224A,0x213964,0x274372,0xEFF5FF,0xA6BCE4,0x8CA7DA,0x6FBDFF,0x5DE7EC,0xC7AAFF,0xFFC88A,0xFF889E},
    {0x19131A,0x2B2026,0x49323A,0x523940,0xFFF4E5,0xD7BFB3,0xB79A93,0xFFB461,0x80DCD1,0xF397B8,0xFFDB83,0xFF8585},
    {0xEBF0F6,0xFFFFFF,0xCFDBE7,0xDFE8F1,0x10243A,0x415973,0x526984,0x007960,0x125BC0,0x7144BD,0xA85400,0xB92A43}
};
inline Palette colors=palettes[0];
inline Color &bg=colors.bg,&panel=colors.panel,&stroke=colors.stroke,&track=colors.track,
             &white=colors.white,&sub=colors.sub,&faint=colors.faint,&mint=colors.mint,
             &blue=colors.blue,&violet=colors.violet,&gold=colors.gold,&pink=colors.pink;
constexpr int W = 1280, H = 720;
inline M5Canvas *screen=nullptr;
inline string fmt(const char *format, ...) {
    char buf[128];
    va_list args;
    va_start(args, format);
    vsnprintf(buf, sizeof(buf), format, args);
    va_end(args);
    return buf;
}
inline Color mix(Color first, Color second, int alpha) {
    auto rb = ((first & 0xff00ff) * (256 - alpha) + (second & 0xff00ff) * alpha) >> 8;
    auto g = ((first & 0x00ff00) * (256 - alpha) + (second & 0x00ff00) * alpha) >> 8;
    return (rb & 0xff00ff) | (g & 0xff00);
}
inline uint16_t pixel(Color c) { return __builtin_bswap16(M5.Display.color565(c >> 16, c >> 8, c)); }
inline void line(int x, int y, int x2, int y2, Color c, float r = 1.5f) {
    // Short anti-aliased chart segments. Avoid a display transaction per pixel.
    auto buf=static_cast<uint16_t *>(screen->getBuffer());
    const float dx=x2-x, dy=y2-y;
    const float inv=1.f/std::max(1.f,dx*dx+dy*dy);
    const auto solid=pixel(c);
    const int margin=int(r)+1;
    for(int b=std::max(0,std::min(y,y2)-margin);b<=std::min(H-1,std::max(y,y2)+margin);b++) {
        for(int a=std::max(0,std::min(x,x2)-margin);a<=std::min(W-1,std::max(x,x2)+margin);a++) {
            const float t=std::clamp(((a-x)*dx+(b-y)*dy)*inv,0.f,1.f);
            const float u=a-x-t*dx,v=b-y-t*dy;
            const float alpha=r+.5f-sqrtf(u*u+v*v);
            if(alpha<=0) continue;
            buf[b*W+a]=alpha>=1?solid:pixel(mix(panel,c,int(alpha*256)));
        }
    }
}
inline void fillArea(int x,int y,int w,int h,Color c) {
    auto dest=static_cast<uint16_t *>(screen->getBuffer())+y*W+x;
    const uint16_t value=pixel(c);
    const uint32_t pair=value|(uint32_t(value)<<16);
    for(int row=0;row<h;row++,dest+=W) {
        int a=x&1;
        if(a) dest[0]=value;
        std::fill_n(reinterpret_cast<uint32_t *>(dest+a),(w-a)/2,pair);
        if((w-a)&1) dest[w-1]=value;
    }
}
inline void box(int x, int y, int w, int h, Color fill = panel, int r = 22) {
    if(w*h<8000) screen->fillRoundRect(x,y,w,h,r,fill);
    else {
        fillArea(x,y+r,w,h-2*r,fill);
        for(int i=0;i<r;i++) {
            const int d=r-int(sqrtf(r*r-(r-1-i)*(r-1-i)));
            fillArea(x+d,y+i,w-2*d,1,fill);
            fillArea(x+d,y+h-1-i,w-2*d,1,fill);
        }
    }
    if (fill == panel) screen->drawRoundRect(x, y, w, h, r, stroke);
}
inline void bar(int x, int y, int w, float pct, Color c, int h = 10) {
    box(x, y, w, h, track, h / 2);
    if (pct > 0) box(x, y, std::clamp(int(w * pct / 100), h, w), h, c, h / 2);
}

// The atlas contains a sorted index and 4-bit alpha masks. Render directly to
// the sprite's byte-swapped RGB565 surface to avoid individual panel writes.
struct __attribute__((packed)) Glyph {
    uint32_t key, offset;
    int8_t left, top;
    uint8_t width, height, advance, unused[3];
};
static_assert(sizeof(Glyph) == 16);
// The embedded data has byte alignment. Use packed entries and byte loads.
inline const uint32_t glyphCount=fontData[0]+256u*fontData[1];
inline const Glyph *glyphs=reinterpret_cast<const Glyph *>(fontData+4);
inline const uint8_t *masks=fontData+4+glyphCount*sizeof(Glyph);

inline const Glyph *lookup(unsigned code, int size) {
    auto key = (uint32_t(size) << 16) | code;
    auto end = glyphs + glyphCount;
    auto it = std::lower_bound(glyphs, end, key, [](const Glyph &g, uint32_t k){ return g.key < k; });
    return it != end && it->key == key ? it : nullptr;
}
inline unsigned codepoint(const char *&p) {
    uint8_t c = *p++;
    if (c < 128) return c;
    unsigned n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    unsigned value = c & (63 >> n);
    while (n--) {
        if ((*p & 0xc0) != 0x80) return '?';
        value = (value << 6) | (*p++ & 63);
    }
    return value > 65535 ? '?' : value;
}
inline int width(const string &s, int size) {
    int n = 0;
    for (const char *p = s.c_str(); *p;) {
        auto g = lookup(codepoint(p), size);
        n += g ? g->advance : 24;
    }
    return n;
}
enum Align { Left, Center, Right };
inline void text(int x, int y, const string &s, int size = 22, Color c = white,
                 int limit = W, Align align = Left, Color surface = panel) {
    const int span = width(s, size);
    const bool clip = span > limit;
    const int w = std::min(span, limit);
    if (align == Right) x -= w;
    if (align == Center) x -= w / 2;
    const int edge = x + w;
    uint16_t palette[16];
    for (int i = 1; i < 16; i++) palette[i] = pixel(mix(surface, c, i * 256 / 15));
    auto buf = static_cast<uint16_t *>(screen->getBuffer());
    for (const char *p = s.c_str(); *p;) {
        const char *start = p;
        auto g = lookup(codepoint(p), size);
        bool last = clip && x + (g ? g->advance : 24) > edge - size;
        if (last) g = lookup(0x2026, size);
        if (!g) {
            // Runtime Chinese host/model names outside the UI subset.
            screen->setFont(&fonts::efontCN_24);
            screen->setTextColor(c, surface);
            screen->drawString(string(start, p).c_str(), x, y - 12);
            x += 24;
            if (last) break;
            continue;
        }
        const uint8_t *mask = masks + g->offset;
        for (int row = 0; row < g->height; row++) {
            const int py = y + g->top + row;
            if (py < 0 || py >= H) continue;
            for (int col = 0; col < g->width; col++) {
                const int px = x + g->left + col, i = row * g->width + col;
                int a = (mask[i >> 1] >> (4 * (i & 1))) & 15;
                if (a && px >= 0 && px < W) buf[py * W + px] = palette[a];
            }
        }
        x += g->advance;
        if (last) break;
    }
}
inline void badge(int x, int y, const string &s, Color c, int maxWidth = 195) {
    int w = std::min(width(s, 18) + 28, maxWidth);
    Color fill = mix(panel, c, 31);
    box(x - w, y - 18, w, 36, fill, 12);
    text(x - w/2, y, s, 18, c, w - 14, Center, fill);
}
enum Icon { Chip, Memory, Bolt, Traffic, Gpu, Layers, Link };
inline void icon(int x, int y, Icon type, Color c) {
    auto l = [=](int a, int b, int d, int e) { line(x+a,y+b,x+d,y+e,c,1.35f); };
    switch (type) {
    case Chip:
        for (int i = -1; i <= 1; ++i) {
            l(i*6,-12,i*6,-9); l(i*6,9,i*6,12); l(-12,i*6,-9,i*6); l(9,i*6,12,i*6);
        }
        for (int i = 0; i < 2; i++) screen->drawRoundRect(x-9+i,y-9+i,19-2*i,19-2*i,4,c);
        box(x-4,y-4,9,9,c,2); break;
    case Memory:
        for (int i=0;i<2;i++) screen->drawRoundRect(x-13+i,y-8+i,27-2*i,16-2*i,3,c);
        for(int i=-1;i<=1;i++) { l(i*7,-3,i*7,2); l(i*7,8,i*7,11); }
        break;
    case Bolt:
        screen->fillTriangle(x+4,y-14,x-10,y+2,x+2,y+2,c);
        screen->fillTriangle(x-4,y+14,x+10,y-2,x-2,y-2,c); break;
    case Traffic:
        l(-6,-10,-6,10); l(-11,5,-6,10); l(-1,5,-6,10);
        l(6,10,6,-10); l(1,-5,6,-10); l(11,-5,6,-10); break;
    case Gpu:
        for(int i=0;i<2;i++) screen->drawRoundRect(x-13+i,y-9+i,27-2*i,18-2*i,4,c);
        screen->drawCircle(x-5,y,4,c); screen->drawCircle(x+5,y,4,c);
        l(-8,11,4,11); break;
    case Layers:
        l(-12,-5,0,-11); l(0,-11,12,-5); l(-12,-5,0,1); l(0,1,12,-5);
        for (int i=1;i<=7;i+=6) { l(-12,i,0,i+6); l(0,i+6,12,i); }
        break;
    case Link:
        for (int i = 0; i < 4; i++) box(x-12+i*7,y+4-i*5,4,6+i*5,c,2);
        break;
    }
}
inline void title(int x, int y, Icon symbol, Color c, const string &name) {
    icon(x+37, y+38, symbol, c);
    text(x+64, y+38, name);
}

struct History {
    static constexpr int N = 60;
    std::array<float,N> load, rx, tx;
    History() { load.fill(-1); rx.fill(-1); tx.fill(-1); }
    void append(const Snapshot &s) {
        for(auto values : {&load,&rx,&tx}) std::rotate(values->begin(),values->begin()+1,values->end());
        load.back() = s.cpu; rx.back() = s.rx; tx.back() = s.tx;
    }
};
} // namespace ui
