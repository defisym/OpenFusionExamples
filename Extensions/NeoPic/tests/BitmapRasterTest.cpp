#include "Graphics/Bitmap.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

using namespace ofe::graphics;
using Byte = unsigned char;
struct Image {
    int w, h, bytes, pitch, stride;
    std::vector<Byte> color, alpha;
    Image(int w,int h,int bytes) : w(w), h(h), bytes(bytes), pitch(w*bytes+5), stride(w+3),
        color(h*pitch,0xab), alpha(h*stride,0xcd) {}
    Bitmap view() {
        return {color.data(),alpha.data()+(h-1)*stride,w,h,pitch,-stride,bytes};
    }
    Byte* pixel(int x,int y) { return color.data()+y*pitch+x*bytes; }
    Byte& opacity(int x,int y) { return alpha[(h-1-y)*stride+x]; }
    bool operator==(const Image&) const = default;
};

static void Check(int w, int h, int bytes) {
    Image src(w,h,bytes);
    for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
        src.opacity(x,y) = Byte(x+y*31);
        if (bytes==4) src.pixel(x,y)[3] = Byte(7*x+y*13+1);
        for (int c=0; c<3; ++c) src.pixel(x,y)[c] = Byte(x*19+y*67+c*29);
    }
    Image dst(w,h,bytes), reference = dst;
    const double m[3][3] = {{1.25,0.2,-1.0},{0.042,1.1,3.25},{0.00071,-0.0001,1}};
    assert(ProjectBitmap(src.view(),dst.view(),m,-3,1));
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
                c |= (unsigned(src.pixel(x,y)[2-j]/(premul ? a/255.0 : 1.0)) & 255) << (8*j);
            return c;
        };
        unsigned match = k==-1 ? key(0,0) : unsigned(k);
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
            if (key(x,y)==match) expected.opacity(x,y)=0;
            else if (alpha!=-1) expected.opacity(x,y)=Byte(alpha);
        }
        assert(KeyBitmap(actual.view(),k,alpha,premul));
        assert(actual==expected);
    }
    if (w >= 4) {
        auto keyed = src;
        keyed.opacity(1,0) = 64;
        keyed.pixel(1,0)[0] = 0x12;
        keyed.pixel(1,0)[1] = 0x34;
        keyed.pixel(1,0)[2] = 0x56;
        assert(KeyBitmap(keyed.view(),0x123456,-1,false));
        assert(keyed.opacity(1,0)==0);
        auto noAlpha = keyed.view();
        noAlpha.alpha = nullptr;
        assert(!KeyBitmap(noAlpha,0,-1,false));
        assert(!ProjectBitmap(noAlpha,dst.view(),m,0,0));
        assert(BlurBitmap(noAlpha,1,1));
    }
    auto blurred = src;
    assert(BlurBitmap(blurred.view(),1,2));
    auto pass = [&](Image image,bool vertical) {
        auto out = image;
        auto b = image.view();
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) for (int c=0; c<4; ++c) {
            auto sample = [&](int d) {
                int i = std::clamp(x+(vertical?0:d),0,w-1);
                int j = std::clamp(y+(vertical?d:0),0,h-1);
                return c==3 ? b.alpha[j*b.alphaPitch+i] : b.color[j*b.pitch+i*b.bytes+c];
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
    const auto count = BlurScratchSize(src.view(),3);
    const unsigned guard = 0x12345678u;
    std::vector<unsigned> scratch(count+2,guard);
    for (int r : {0,1,15,181,254}) {
        Image expected = src, actual = src;
        assert(BlurBitmap(expected.view(),r,1));
        assert(BlurBitmap(actual.view(),r,3,scratch.data()+1,count));
        assert(expected==actual);
        assert(scratch.front()==guard && scratch.back()==guard);
        if (!r) assert(actual==src);
    }
    auto shortBuffer = src;
    assert(BlurBitmap(shortBuffer.view(),1,3,scratch.data()+1,1));
    assert(shortBuffer==blurred);
    assert(scratch.front()==guard && scratch.back()==guard);
}

int main() {
    Image small(512,256,3), large(513,256,3);
    assert(BlurScratchSize(small.view(),-1)==BlurScratchSize(small.view(),1));
    assert(BlurScratchSize(large.view(),-1)==BlurScratchSize(large.view(),4));
    for (int y=0; y<large.h; ++y) for (int x=0; x<large.w; ++x) {
        large.opacity(x,y) = Byte(x+7*y);
        large.pixel(x,y)[1] = Byte(13*x+y);
    }
    auto manual = large;
    assert(BlurBitmap(large.view(),181,-1));
    assert(BlurBitmap(manual.view(),181,8));
    assert(large==manual);
    for (int bytes : {3,4}) for (int w : {1,2,3,4,7,65,128,257})
        Check(w,17,bytes);
    Check(513,259,3);
    Check(513,259,4);
    Image opaque(17,9,4);
    for (int y=0; y<opaque.h; ++y) for (int x=0; x<opaque.w; ++x)
        opaque.pixel(x,y)[3] = Byte(x+17*y);
    auto before = opaque;
    auto noAlpha = opaque.view();
    noAlpha.alpha = nullptr;
    assert(BlurBitmap(noAlpha,15,1) && opaque==before);
    std::puts("PASS projection, key, blur, separate alpha, pitches, tails and row bands");
}
