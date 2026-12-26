#include "NeoPicRaster.h"
#include <cstdio>
#include <cstdlib>

using Image = NeoPicPixels;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr,"Failure at %d\n",__LINE__); std::abort(); } } while (false)

int main() {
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
