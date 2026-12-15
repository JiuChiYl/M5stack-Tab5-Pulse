#pragma once
#include "graphics.hpp"

namespace ui::curve {
constexpr int gap=-20000;
using Samples=std::array<float,60>;

// Monotone Hermite interpolation. Limit tangents at extrema and gaps so a
// narrow peak never invents a higher value or connects two missing samples.
struct Path {
    float slope[61]{};
    void prepare(const Samples &s,float expired) {
        for(int i=0;i<59;i++) {
            float a=i?s[i-1]:expired, b=s[i], c=s[i+1];
            float d=b-a,e=c-b;
            slope[i+1]=a>=0 && b>=0 && c>=0 && d*e>0 ? 2*d*e/(d+e) : 0.f;
        }
    }
    void sample(int *out,int w,int h,const Samples &s,float expired,float scale,float phase) const {
        const float step=59.f/w;
        for(int i=0;i<=w;i++) {
            float t=(i==w?59.f:step*i)+phase;
            int k=std::min(59,int(t));
            float u=t-k, a=k?s[k-1]:expired, b=s[k], value;
            if(a<0 || b<0) value=u>.9999f?b:u<.0001f?a:-1;
            else {
                float d=b-a;
                float m=slope[k],n=slope[k+1];
                value=a+u*(m+u*(3*d-2*m-n+u*(m+n-2*d)));
                value=std::max(0.f,value);
            }
            out[i]=value<0 ? gap : std::clamp(int(16*h+.5f-value*scale),0,16*h);
        }
    }
};

// At most 90 pixels of vertical travel between two columns. Normalise
// perpendicular distance in Q12 via a shared table, outside the frame loop.
struct Coverage {
    uint16_t cosine[1441];
    uint8_t side[33];
    void init() {
        for(int i=0;i<=1440;i++) cosine[i]=int(.5f+65536.f/sqrtf(float(i*i+256)));
        for(int i=0;i<=32;i++) side[i]=std::clamp(int(32.5f-sqrtf(float(256+i*i))),0,16);
    }
};
inline Coverage *lut=nullptr;
struct Paint {
    uint16_t ramp[92],ink[17],grid;
    void init(int h,Color c,bool panelOrder) {
        auto convert=[&](Color v){auto p=pixel(v);return panelOrder?__builtin_bswap16(p):p;};
        for(int i=0;i<=h;i++) ramp[i]=convert(mix(panel,c,16+70*(h-i)/h));
        for(int i=0;i<=16;i++) ink[i]=convert(mix(panel,c,i*16));
        grid=convert(track);
    }
    void draw(uint16_t *dest,int i,int w,int h,const int *pos,float radius) const {
        auto col=dest+8;
        std::fill_n(dest,h+17,ink[0]);
        if(i<=w && (i%8)<4) col[0]=col[h/2]=col[h]=grid;
        if(i<=w && pos[i]!=gap) {
            int start=(pos[i]>>4)+1;
            if(start<=h) memcpy(col+start,ramp+start,(h+1-start)*2);
        }
        // A 3 px stroke has a 2 px footprint either side of the centre.
        // Merge coverage before blending, so joins do not get darker.
        if(i<=w+1) {
            uint8_t alpha[100]{};
            int top=h+4,bottom=-4;
            for(int j=std::max(0,i-2);j<=std::min(w-1,i+1);j++) {
                int a=pos[j],b=pos[j+1];
                if(a==gap || b==gap) continue;
                int dy=b-a, dx=i-j, norm=256+dy*dy, inv=lut->cosine[abs(dy)];
                int lo=(std::min(a,b)>>4)-1,hi=(std::max(a,b)>>4)+2;
                top=std::min(top,lo); bottom=std::max(bottom,hi);
                for(int y=lo;y<=hi;y++) {
                    int v=y*16-a,proj=256*dx+v*dy,amount=0;
                    if(proj>=0 && proj<=norm)
                        amount=std::clamp(32-((abs(v-dx*dy)*inv+2048)>>12),0,16);
                    else {
                        int offset=proj<0?abs(dx):abs(dx-1);
                        int dist=proj<0?abs(v):abs(v-dy);
                        if(dist<32 && offset<2) amount=offset?lut->side[dist]:std::min(16,32-dist);
                    }
                    alpha[y+2]=std::max<int>(alpha[y+2],amount);
                }
            }
            for(int y=top;y<=bottom;y++) if(alpha[y+2]) col[y]=ink[alpha[y+2]];
        }
        if(pos[w]!=gap && i>=w-8) {
            float center=pos[w]/16.f;
            for(int b=(pos[w]>>4)-7;b<=(pos[w]>>4)+8;b++) {
                float dy=b-center,d2=(i-w)*(i-w)+dy*dy;
                int core=std::clamp(int((16.f-d2)*2.25f),0,16);
                int glow=std::clamp(int((radius*radius+radius-d2)*.42f),0,5);
                int a=std::max(core,glow);
                if(a) col[b]=ink[a];
            }
        }
    }
};
} // namespace ui::curve

namespace ui {
inline void graph(int x,int y,int w,int h,const std::array<float,60> &data,float maximum,Color color) {
    curve::Path path;
    curve::Paint paint;
    paint.init(h,color,false);
    path.prepare(data,-1);
    int pos[440];
    path.sample(pos,w,h,data,-1,16.f*h/maximum,1.f);
    uint16_t pixels[128];
    auto buf=static_cast<uint16_t *>(screen->getBuffer());
    // The page cache is landscape, whereas the live LCD buffer is portrait.
    // Transpose small tiles in internal RAM to keep PSRAM writes sequential.
    constexpr int stride=32;
    static auto tile=static_cast<uint16_t *>(heap_caps_malloc(108*stride*2,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT));
    if(!tile) return;
    for(int i=0;i<=w+8;i+=stride) {
        int count=std::min(stride,w+9-i);
        for(int j=0;j<count;j++) {
            paint.draw(pixels,i+j,w,h,pos,6.7f);
            for(int b=0;b<h+17;b++) tile[b*stride+j]=pixels[b];
        }
        for(int b=0;b<h+17;b++) memcpy(buf+(y-8+b)*W+x+i,tile+b*stride,count*2);
    }
}
} // namespace ui
