#include "Graphics/Raster.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

using namespace ofe::graphics;
using Byte = unsigned char;
struct Image {
    int w, h, pitch, stride;
    std::vector<std::uint32_t> color;
    std::vector<Byte> alpha;
    Image(int w,int h) : w(w), h(h), pitch(w+1), stride(w+3),
        color(h*pitch,0xababababu), alpha(h*stride,0xcd) {}
    PixelView view(bool opacity = true) {
        return PixelView::Bgrx({color.data(),pitch},
            {opacity ? alpha.data()+(h-1)*stride : nullptr,-stride},{w,h});
    }
    Byte* pixel(int x,int y) { return reinterpret_cast<Byte*>(color.data()+y*pitch+x); }
    Byte& opacity(int x,int y) { return alpha[(h-1-y)*stride+x]; }
    bool operator==(const Image&) const = default;
};

static void Check(int w, int h) {
    Image src(w,h);
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
        src.opacity(x,y) = Byte(x+y*31);
        src.pixel(x,y)[3] = Byte(7*x+y*13+1);
        for (int c=0; c<3; ++c) src.pixel(x,y)[c] = Byte(x*19+y*67+c*29);
    }
    Image dst(w,h), reference = dst;
    const double m[3][3] = {{1.25,0.2,-1.0},{0.042,1.1,3.25},{0.00071,-0.0001,1}};
    auto destination = dst.view();
    assert(Raster::Project(src.view(),destination,m,-3,1));
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
        auto dot = [&](int k) { return (x-3)*m[k][0]+(y+1)*m[k][1]+m[k][2]; };
        int u = std::clamp(int(dot(0)/dot(2)),0,w-1);
        int v = std::clamp(int(dot(1)/dot(2)),0,h-1);
        std::copy_n(src.pixel(u,v),3,reference.pixel(x,y));
        reference.opacity(x,y) = src.opacity(u,v);
    }
    assert(dst==reference);
    for (bool premul : {false,true}) for (int alpha : {-1,123}) for (int k : {-1,0x00123456}) {
        auto actual = src, expected = src;
        auto key = [&](int x,int y) {
            unsigned c = 0, a = src.opacity(x,y);
            if (premul && !a) return 0u;
            for (int j=0; j<3; ++j)
                c |= std::min(255u,unsigned(src.pixel(x,y)[2-j]/(premul ? a/255.0 : 1.0))) << (8*j);
            return c;
        };
        unsigned match = k==-1 ? key(0,0) : unsigned(k);
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
            if (key(x,y)==match) expected.opacity(x,y)=0;
            else if (alpha!=-1) expected.opacity(x,y)=Byte(alpha);
            const unsigned before=src.opacity(x,y), after=expected.opacity(x,y);
            if (premul && before!=after) for (int j=0; j<3; ++j)
                expected.pixel(x,y)[j] = before ? Byte(std::min(after,
                    (src.pixel(x,y)[j]*after+before/2)/before)) : 0;
        }
        auto actualView = actual.view();
        assert(Raster::ChangeAlpha(actualView,k,alpha,premul));
        assert(actual==expected);
    }
    if (w >= 4) {
        auto keyed = src;
        keyed.opacity(1,0) = 64;
        keyed.pixel(1,0)[0] = 0x12;
        keyed.pixel(1,0)[1] = 0x34;
        keyed.pixel(1,0)[2] = 0x56;
        auto keyedView = keyed.view();
        assert(Raster::ChangeAlpha(keyedView,0x123456,-1,false));
        assert(keyed.opacity(1,0)==0);
        auto noAlpha = keyed.view(false);
        assert(!Raster::ChangeAlpha(noAlpha,0,-1,false));
        assert(Raster::Project(noAlpha,destination,m,0,0));
        assert(dst.opacity(0,0)==255);
        assert(!Raster::Project(destination,destination,m,0,0));
        assert(Raster::StackBlur(noAlpha,1,1));
    }
    auto blurred = src;
    auto blurredView = blurred.view();
    assert(Raster::StackBlur(blurredView,1,2));
    auto pass = [&](Image image,bool vertical) {
        auto out = image;
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) for (int c=0; c<4; ++c) {
            auto sample = [&](int d) {
                int i = std::clamp(x+(vertical?0:d),0,w-1);
                int j = std::clamp(y+(vertical?d:0),0,h-1);
                return c==3 ? image.opacity(i,j) : image.pixel(i,j)[c];
            };
            auto value = Byte((sample(-1)+2*sample(0)+sample(1))/4);
            if (c==3) out.opacity(x,y)=value;
            else out.pixel(x,y)[c]=value;
        }
        return out;
    };
    assert(blurred==pass(pass(src,false),true));

    // Reuse dirty storage across different radii. The guard words must
    // survive both an exact-size workspace and a too-short borrowed span.
    const auto count = Raster::BlurScratchSize(src.view(),3);
    const unsigned guard = 0x12345678u;
    std::vector<unsigned> scratch(count+2,guard);
    for (int r : {0,1,15,181,254}) {
        Image expected = src, actual = src;
        auto expectedView = expected.view();
        assert(Raster::StackBlur(expectedView,r,1));
        auto actualView = actual.view();
        assert(Raster::StackBlur(actualView,r,3,{scratch.data()+1,count}));
        assert(expected==actual);
        assert(scratch.front()==guard && scratch.back()==guard);
        if (!r) assert(actual==src);
    }
    auto shortBuffer = src;
    auto shortBufferView = shortBuffer.view();
    assert(Raster::StackBlur(shortBufferView,1,3,{scratch.data()+1,1}));
    assert(shortBuffer==blurred);
    assert(scratch.front()==guard && scratch.back()==guard);
}

int main() {
    Image partial(2,1);
    partial.color[0]=0xab640000;
    partial.color[1]=0xab000000;
    partial.opacity(0,0)=128;
    partial.opacity(1,0)=0;
    auto pm=partial.view();
    assert(Raster::ChangeAlpha(pm,0xffffff,128,true));
    assert(partial.color[0]==0xab640000 && partial.color[1]==0xab000000);
    assert(Raster::ChangeAlpha(pm,0xffffff,64,true));
    assert(partial.color[0]==0xab320000 && partial.opacity(0,0)==64);
    assert(Raster::ChangeAlpha(pm,-1,-1,true));
    assert(partial.color[0]==0xab000000 && partial.opacity(0,0)==0);
    Image small(512,256), large(513,256);
    assert(Raster::BlurScratchSize(small.view(),-1)==Raster::BlurScratchSize(small.view(),1));
    assert(Raster::BlurScratchSize(large.view(),-1)==Raster::BlurScratchSize(large.view(),4));
    for (int y=0; y<large.h; ++y) for (int x=0; x<large.w; ++x) {
        large.opacity(x,y) = Byte(x+7*y);
        large.pixel(x,y)[1] = Byte(13*x+y);
    }
    auto manual = large;
    auto largeView = large.view();
    assert(Raster::StackBlur(largeView,181,-1));
    auto manualView = manual.view();
    assert(Raster::StackBlur(manualView,181,8));
    assert(large==manual);
    for (int w : {1,2,3,4,7,65,128,257})
        Check(w,17);
    Check(513,259);
    Image opaque(17,9);
    for (int y=0; y<opaque.h; ++y) for (int x=0; x<opaque.w; ++x)
        opaque.pixel(x,y)[3] = Byte(x+17*y);
    const std::uint32_t packed[] = {0x01020304u};
    PixelView input(packed,{1,1},4);
    assert(input.Mode()==AlphaMode::Embedded && !Raster::StackBlur(input,1,1));
    assert(!Raster::ChangeAlpha(input,-1,0,false));
    assert(!PixelView::Bgrx({opaque.color.data(),16},{},{17,9}).Valid());
    auto before = opaque;
    auto noAlpha = opaque.view(false);
    assert(Raster::StackBlur(noAlpha,15,1) && opaque==before);
    std::puts("PASS projection, key, blur, separate alpha, pitches, tails and row bands");
}
