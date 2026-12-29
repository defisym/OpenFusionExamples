#pragma once

#include "Simd.h"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <system_error>
#include <thread>
#include <vector>
#include <memory>
#include <span>

namespace ofe::graphics::detail {
#if OFE_RASTER_SIMD
// Keep the first difference instead of two running sums. Unsigned wrap
// represents negative differences exactly modulo 2^32.
struct BlurState {
    U32x4 sum{}, delta{};
    void Start(unsigned pixel, int j, int radius) {
        auto v = ExpandBytes(&pixel);
        sum += v * unsigned(radius + 1 - std::abs(j));
        delta += j <= 0 ? -v : v;
    }
    unsigned Step(unsigned first, unsigned mid, unsigned last,
                  unsigned multiplier, int shift) {
        auto packed = __builtin_convertvector((sum*multiplier) >> shift, U8x4);
        sum += delta;
        delta += ExpandBytes(&first) + ExpandBytes(&last) - (ExpandBytes(&mid) << 1);
        return std::bit_cast<unsigned>(packed);
    }
};
#endif

enum class BlurDirection { Horizontal, Vertical };

// Fusion's separable StackBlur kernel on packed ARGB, including the alpha
// channel. Running sums give constant work per pixel even at radius 254.
// Read and write are inlined so split BGR/alpha and packed ARGB share
// the same rounding and border handling without full-frame conversions.
template<BlurDirection direction, class Read, class Write>
void BlurPass(int w, int h, int radius, int workers, Read read, Write write) {
    constexpr bool vertical = direction == BlurDirection::Vertical;
    int lines = vertical ? w : h;
    const unsigned divisor = (radius+1)*(radius+1);
    const int shift = int(std::bit_width(divisor))+8;
    const unsigned multiplier = ((1u<<shift)+divisor-1)/divisor;
#if OFE_RASTER_SIMD
    // Keep adjacent columns together so each source cache line is used in full.
    constexpr int block = 64;
    if (vertical) lines = (w+block-1)/block;
#else
    const int length = vertical ? h : w;
#endif
    workers = (std::min)(lines,workers);
    auto process = [&](int worker) {
        for (int row = worker; row < lines; row += workers) {
#if OFE_RASTER_SIMD
            if constexpr (vertical) {
                BlurState states[block]{};
                const int start = row*block, count = (std::min)(w-start,block);
                for (int j = -radius; j <= radius+1; ++j) {
                    const int sy = std::clamp(j,0,h-1);
                    for (int i = 0; i < count; ++i) states[i].Start(read(start+i,sy),j,radius);
                }
                for (int y = 0; y < h; ++y) {
                    const int first = (std::max)(y-radius,0);
                    const int mid = (std::min)(y+1,h-1);
                    const int last = (std::min)(y+radius+2,h-1);
                    for (int i = 0; i < count; ++i) {
                        const int x = start+i;
                        write(x,y,states[i].Step(read(x,first),read(x,mid),read(x,last),multiplier,shift));
                    }
                }
            } else {
                BlurState state;
                auto* input = read(row,worker);
                for (int j = -radius; j <= radius+1; ++j)
                    state.Start(input[std::clamp(j,0,w-1)],j,radius);
                auto edge = [&](int x) {
                    write(x,row,state.Step(input[(std::max)(x-radius,0)],input[(std::min)(x+1,w-1)],
                                           input[(std::min)(x+radius+2,w-1)],multiplier,shift));
                };
                int x = 0;
                for (; x < (std::min)(radius,w); ++x) edge(x);
                for (; x < w-radius-2; ++x)
                    write(x,row,state.Step(input[x-radius],input[x+1],input[x+radius+2],multiplier,shift));
                for (; x < w; ++x) edge(x);
            }
#else
            const unsigned* input = nullptr;
            if constexpr (!vertical) input = read(row,worker);
            auto sample = [&](int x) {
                x = std::clamp(x,0,length-1);
                if constexpr (vertical) return read(row,x);
                else return input[x];
            };
            int sum[4]{}, left[4]{}, right[4]{};
            auto channel = [](unsigned p,int c) { return int((p >> (8*c)) & 255); };
            for (int j = -radius; j <= radius+1; ++j) {
                const auto p = sample(j);
                for (int c = 0; c < 4; ++c) {
                    const auto v = channel(p,c);
                    sum[c] += (radius+1-std::abs(j))*v;
                    (j <= 0 ? left : right)[c] += v;
                }
            }
            for (int x = 0; x < length; ++x) {
                unsigned result = 0;
                const auto first = sample(x-radius), mid = sample(x+1), last = sample(x+radius+2);
                for (int c = 0; c < 4; ++c) {
                    result |= ((unsigned(sum[c])*multiplier)>>shift) << (8*c);
                    sum[c] += right[c]-left[c];
                    left[c] += channel(mid,c)-channel(first,c);
                    right[c] += channel(last,c)-channel(mid,c);
                }
                if constexpr (vertical) write(row,x,result);
                else write(x,row,result);
            }
#endif
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(workers-1);
    int next = 1;
    try {
        for (; next < workers; ++next) threads.emplace_back(process,next);
    } catch (...) {
        // Complete unstarted bands here and join every live thread.
        for (; next < workers; ++next) process(next);
    }
    process(0);
    for (auto& thread : threads) thread.join();
}

// Finish all reads from the original before the first write back to it.
template<class Read, class Write>
void Blur(int w, int h, int radius, int workers, std::span<std::uint32_t> storage,
          int extraRows, Read read, Write write) {
    const auto count = std::size_t(w)*(h+extraRows);
    std::unique_ptr<std::uint32_t[]> local;
    if (storage.size() < count) {
        local.reset(new std::uint32_t[count]);
        storage = {local.get(),count};
    }
    auto* scratch = storage.data();
    BlurPass<BlurDirection::Horizontal>(w,h,radius,workers,
        [&](int y,int worker) { return read(y,extraRows ? scratch+(h+worker)*w : nullptr); },
        [=](int x,int y,unsigned pixel) { scratch[y*w+x] = pixel; });
    BlurPass<BlurDirection::Vertical>(w,h,radius,workers,
        [=](int x,int y) { return scratch[y*w+x]; },write);
}
} // namespace ofe::graphics::detail
