#include "NeoPicRaster.h"
#include "Graphics/BlurWorkers.h"
#include <cstdio>
#include <cstdlib>

using ofe::graphics::BlurWorkers;
static_assert(BlurWorkers(-1,512,256,16) == 1);
static_assert(BlurWorkers(-1,513,256,16) == 4);
static_assert(BlurWorkers(-1,1920,1080,2) == 2);
static_assert(BlurWorkers(-1,1920,1080,0) == 1);
static_assert(BlurWorkers(8,256,256,16) == 8);
static_assert(BlurWorkers(12,1920,1080,8) == 8);
static_assert(BlurWorkers(0,1920,1080,8) == 1);

using Image = NeoPicPixels;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"Failure at %d\n",__LINE__); std::abort(); } } while (false)

// Compare actual bytes, including unaligned destinations and incomplete vectors.
static void CheckKernels() {
    NeoPicRaster renderer;
    using namespace ofe::graphics;
    std::uint32_t rows[] = {4,5,6,0xdeadbeef,1,2,3,0xdeadbeef};
    PixelView flipped(rows+4,{3,2},-16);
    auto copy = Raster::Mirror(flipped,false);
    CHECK(copy->Data()[0]==4 && copy->Data()[5]==3);
    std::uint8_t bytes[24]{};
    flipped.Upload(bytes,sizeof(bytes),false);
    CHECK(bytes[2]==1 && bytes[22]==6);
    try {
        PixelView bad(rows,{3,2},8);
        CHECK(false);
    } catch (const std::invalid_argument&) {}
    for (int w : {1, 2, 3, 4, 5, 7, 8, 15, 16, 17, 257}) {
        Image src({w,5});
        CHECK(src.IsTransparent());
        src.Data()[w*5-1] = 0x01000000;
        CHECK(!src.IsTransparent());
        for (int i = 0; i < w*5; ++i) src.Data()[i] = 0x9e3779b9u * i;
        for (bool pm : {false,true}) {
            std::vector<std::uint8_t> bytes(w*20+2, 0xaa);
            src.Upload(bytes.data()+1,w*20,pm);
            CHECK(bytes.front()==0xaa && bytes.back()==0xaa);
            for (int i = 0; i < w*5; ++i) {
                const unsigned pixel = src.Data()[i], a = pixel >> 24;
                CHECK(bytes[4*i+4]==a);
                for (int c = 0; c < 3; ++c) {
                    auto v = (pixel >> (16-8*c)) & 255;
                    CHECK(bytes[4*i+1+c]==(pm ? (v*a+127)/255 : v));
                }
            }
        }
        auto reversed = renderer.Mirror(src,true);
        auto* row = static_cast<Image&>(*reversed).Data();
        for (int i = 0; i < w*5; ++i)
            CHECK(row[i]==src.Data()[(i/w+1)*w-1-i%w]);
        for (int alpha : {-1, 0, 137, 255}) {
            auto keyed = ofe::graphics::Raster::ChangeAlpha(src,-1,alpha);
            for (int i = 0; i < w*5; ++i) {
                unsigned p = src.Data()[i], rgb = p & 0xffffff;
                CHECK(keyed->Data()[i]==(!rgb ? 0u : alpha==-1 ? p : rgb|(unsigned(alpha)<<24)));
            }
        }
    }
}

static void CheckRaster() {
    using namespace ofe::graphics;
    Image ramp({256,256});
    for (unsigned i = 0; i < 65536; ++i)
        ramp.Data()[i] = ((i >> 8) << 24) | (i & 255)*0x010101u;
    std::vector<std::uint8_t> rgba(65536*4);
    ramp.Upload(rgba.data(),rgba.size(),true);
    for (unsigned i = 0; i < 65536; ++i) {
        unsigned expected = ((i & 255)*(i >> 8)+127)/255;
        for (int c = 0; c < 3; ++c) CHECK(rgba[i*4+c]==expected);
        CHECK(rgba[i*4+3]==(i >> 8));
    }

    // Independent triangular convolution across block edges, with a padded
    // bottom-up source and reusable workspace. Radius 3 has exact divisor 16.
    constexpr int w = 131, h = 13, pitch = w+2;
    std::vector<unsigned> storage(pitch*h), scratch(w*h), tmp(w*h);
    for (unsigned i = 0; i < storage.size(); ++i) storage[i] = 2654435761u*i;
    PixelView src(storage.data()+(h-1)*pitch,{w,h},-pitch*4);
    auto sample = [](auto at) {
        unsigned p = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            unsigned sum = 0;
            for (int j = -3; j <= 3; ++j)
                sum += ((at(j) >> shift) & 255)*(4-std::abs(j));
            p |= (sum/16) << shift;
        }
        return p;
    };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        tmp[y*w+x] = sample([&](int j){ return src.Row(y)[std::clamp(x+j,0,w-1)]; });
    auto result = Raster::StackBlur(src,3,1,3,scratch);
    CHECK(scratch==tmp);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
        CHECK(result->Data()[y*w+x]==sample([&](int j){ return tmp[std::clamp(y+j,0,h-1)*w+x]; }));
}

int main() {
    CheckRaster();
    CheckKernels();
    NeoPicRaster renderer;
    Image input({2,1});
    input.Data()[0] = 0xffff0000;
    input.Data()[1] = 0x000000ff;
    bool called = false;
    renderer.WithTransformedBitmap(input,{1,1,90,0,0,false},
        [&](const NeoPicTexture& texture,int x,int y) {
            auto& image = static_cast<const Image&>(texture);
            CHECK(image.GetSize() == Image::Size{1,2});
            CHECK(x == 0 && y == 2);
            CHECK(image.Data()[0] == input.Data()[1] && image.Data()[1] == input.Data()[0]);
            called = true;
        });
    CHECK(called);
    called = false;
    renderer.WithTransformedBitmap(input,{2,1,0,0,0,true},
        [&](const NeoPicTexture& texture,int,int) {
            auto& image = static_cast<const Image&>(texture);
            CHECK(image.GetSize() == Image::Size{4,1});
            CHECK(image.Data()[1] == 0xbfff0000 && image.Data()[2] == 0x40ff0000);
            called = true;
        });
    CHECK(called);
    CHECK(renderer.OffsetImage(input,-1,0,false)->IsTransparent());
    CHECK(!renderer.OffsetImage(input,-1,0,true)->IsTransparent());
    CHECK(!renderer.Mosaic(input,{0,10}));

    auto keyed = ofe::graphics::Raster::ChangeAlpha(input,0x0000ff,128);
    CHECK(keyed->Data()[0] == 0x00ff0000 && keyed->Data()[1] == 0x800000ff);
    CHECK(ofe::graphics::Raster::ChangeAlpha(input,-1,-1)->IsTransparent());
    CHECK(input.Data()[0] == 0xffff0000);
    Image impulse({3,1});
    impulse.Data()[1] = 0xffffffff;
    auto blur = ofe::graphics::Raster::StackBlur(impulse,1,1,2);
    CHECK(blur->Data()[0] == 0x3f3f3f3f && blur->Data()[1] == 0x7f7f7f7f && blur->Data()[2] == 0x3f3f3f3f);
    Image solid({1,1});
    solid.Data()[0] = 0xffffffff;
    CHECK(ofe::graphics::Raster::StackBlur(solid,254,100,-1)->Data()[0] == 0xffffffff);
    int hx = 1, hy = 0;
    CHECK(!ofe::graphics::Raster::Perspective(input,L"{{1,0,0},{0,0,0},{0,0,1}}",hx,hy));
    CHECK(!ofe::graphics::Raster::Perspective(input,L"{{1,0,0},{0,1,0},{-1,0,1}}",hx,hy));
    auto warp = ofe::graphics::Raster::Perspective(input,L"{{2,0,0},{0,1,0},{0,0,1}}",hx,hy);
    CHECK(warp && warp->GetSize() == Image::Size{4,1} && hx == 2 && hy == 0);
    CHECK(warp->Data()[1] == 0xffff0000 && warp->Data()[2] == 0x000000ff);
    CHECK(!ofe::graphics::Raster::Resize(input,{INT32_MAX,2}));

    NeoPicRenderer::Tiles tiles;
    for (int i = 0; i < 9; ++i) {
        auto tile = std::make_shared<Image>(Image::Size{2,2});
        std::fill_n(tile->Data(),4,0xff000000u+i);
        tiles[i] = tile;
    }
    const NeoPicRenderer::Transform t{1,1,0,0,0,false};
    auto result = renderer.RenderNineSlice(tiles,{7,7},false,true,t);
    CHECK(result.image);
    const auto* pixels = static_cast<Image&>(*result.image).Data();
    CHECK(pixels[0]==0xff000000 && pixels[32]==0xff000004 && pixels[48]==0xff000008);
    CHECK(!renderer.RenderNineSlice(tiles,{7,7},false,false,t).image);
    auto small = renderer.RenderNineSlice(tiles,{2,2},true,false,t);
    CHECK(small.image && small.scaleX == .5f && small.scaleY == .5f);
    CHECK(pixels[32]==0xff000004);
    std::puts("PASS Android raster, rotation, filtered alpha and tiled composition");
}
