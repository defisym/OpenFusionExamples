// Compile separately with Graphics/Raster.cpp and C++20 optimization enabled.
#include "Graphics/Raster.h"
#include <chrono>
#include <cstdio>

using namespace ofe::graphics;

template<class F>
static double Measure(int repeats, F run) {
    using Clock = std::chrono::steady_clock;
    run();
    auto start = Clock::now();
    for (int i = 0; i < repeats; ++i) run();
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count()/repeats;
}

int main(int argc, char** argv) {
    // Optional binary output for byte comparison between independent builds.
    if (argc == 2) {
        auto* file = std::fopen(argv[1],"wb");
        if (!file) return 1;
        for (int w : {1,2,3,5,17,64,127,513}) {
            PixelBuffer src({w,19});
            for (int i = 0; i < w*19; ++i) src.Data()[i] = unsigned(i)*2654435761u;
            for (int r : {0,1,2,7,12,32,71,128,253,254}) {
                auto dst = Raster::StackBlur(src,r,1,2);
                if (std::fwrite(dst->Data(),4,w*19,file) != std::size_t(w*19)) return 1;
            }
        }
        if (std::fclose(file)) return 1;
    }

    constexpr int w = 1920, h = 1080;
    PixelBuffer src({w,h});
    for (int i = 0; i < w*h; ++i) src.Data()[i] = unsigned(i)*2654435761u;
    std::vector<std::uint8_t> rgba(4*w*h);
    auto upload = Measure(30,[&]{ src.Upload(rgba.data(),rgba.size(),true); });
    auto blur = Measure(5,[&]{ Raster::StackBlur(src,15,1,1); });
    std::printf("ms upload %.2f blur %.2f\n",upload,blur);
}
