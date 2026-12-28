#include "Raster.h"
#include <cmath>
#include <bit>
#include <sstream>
#include <thread>
#include <cstring>

// Only mobile builds and dedicated kernel tests opt in. Desktop builds
// keep the software path even when the compiler supports vector extensions.
#ifndef OFE_RASTER_ENABLE_SIMD
#define OFE_RASTER_ENABLE_SIMD 0
#endif
#if OFE_RASTER_ENABLE_SIMD && !defined(OFE_RASTER_FORCE_SCALAR) && \
    (defined(__clang__) || (defined(__GNUC__) && __GNUC__ >= 12)) && \
    (defined(__ARM_NEON) || defined(__SSE2__)) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define OFE_RASTER_SIMD 1
#else
#define OFE_RASTER_SIMD 0
#endif

namespace ofe::graphics {
using Image = PixelBuffer;
namespace {
#if OFE_RASTER_SIMD
using U32x4 = std::uint32_t __attribute__((vector_size(16)));
using U8x4 = std::uint8_t __attribute__((vector_size(4)));

U32x4 Load4(const void* p) {
    U32x4 v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}
void Store4(void* p, U32x4 v) { std::memcpy(p, &v, sizeof(v)); }

// Round each 8-bit product exactly as (channel * alpha + 127) / 255.
// Eight 16-bit products fit even after adding the rounding bias.
using U16x8 = std::uint16_t __attribute__((vector_size(16)));
U16x8 Premultiply(U16x8 channel, U16x8 alpha) {
    auto n = channel * alpha + 128;
    return (n + (n >> 8)) >> 8;
}

U32x4 Convert(U32x4 p) {
    U16x8 pairs = std::bit_cast<U16x8>(p);
    auto alpha = __builtin_shufflevector(pairs,pairs,1,1,3,3,5,5,7,7) >> 8;
    auto br = Premultiply(pairs & 255,alpha);
    auto ga = Premultiply(pairs >> 8,alpha);
    auto rb = __builtin_shufflevector(br,br,1,0,3,2,5,4,7,6);
    auto rgba = std::bit_cast<U32x4>(rb | (ga << 8));
    return (rgba & 0xffffffu) | (p & 0xff000000u);
}

U32x4 Channels(unsigned pixel) {
    U8x4 bytes;
    std::memcpy(&bytes, &pixel, sizeof(bytes));
    return __builtin_convertvector(bytes, U32x4);
}
#endif

}

// Sample in premultiplied space to avoid color fringes at transparent edges.
std::uint32_t Raster::Filter(const PixelView& src, double x, double y) {
    const auto [w,h] = src.GetSize();
    x = std::clamp(x - .5, 0., w - 1.);
    y = std::clamp(y - .5, 0., h - 1.);
    int x0 = int(x), y0 = int(y);
    double alpha = 0, channels[3]{};
    for (int j = 0; j <= 1; ++j) {
        for (int i = 0; i <= 1; ++i) {
            auto pixel = src.Row(std::min(y0+j,h-1))[std::min(x0+i,w-1)];
            double a = (pixel >> 24) * (i ? x-x0 : 1-x+x0) * (j ? y-y0 : 1-y+y0);
            alpha += a;
            for (int k = 0; k < 3; ++k) channels[k] += ((pixel >> (k*8)) & 255) * a;
        }
    }
    if (alpha < .5) return 0;
    auto result = std::uint32_t(alpha + .5) << 24;
    for (int k = 0; k < 3; ++k) result |= std::uint32_t(channels[k]/alpha + .5) << (k*8);
    return result;
}

std::shared_ptr<Image> Raster::Resize(const PixelView& src, Size size) {
    auto dst = Allocate(size);
    if (!dst) return {};
    const auto [w,h] = src.GetSize();
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
            dst->Data()[y*size.width+x] = Filter(src,(x+.5)*w/size.width,(y+.5)*h/size.height);
    return dst;
}

bool PixelBuffer::IsTransparent() const {
    std::size_t n = 0;
#if OFE_RASTER_SIMD
    for (; n + 4 <= pixels.size(); n += 4) {
        const auto a = Load4(Data()+n) >> 24;
        if (a[0] | a[1] | a[2] | a[3]) return false;
    }
#endif
    return std::none_of(pixels.begin()+n, pixels.end(), [](auto argb) { return argb >> 24; });
}

void PixelBuffer::Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const {
    PixelView(*this).Upload(out, capacity, premultiply);
}

void PixelView::Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const {
    if (!out || capacity < std::size_t(size.width)*size.height*4) throw std::invalid_argument("Short RGBA buffer");
    const std::size_t count = size.width;
    for (int y = 0; y < size.height; ++y) {
        auto* row = Row(y);
        std::size_t n = 0;
#if OFE_RASTER_SIMD
        for (; n + 4 <= count; n += 4, out += 16) {
            auto p = Load4(row+n);
            Store4(out, premultiply ? Convert(p) :
                (p & 0xff00ff00u) | ((p >> 16) & 255u) | ((p & 255u) << 16));
        }
#endif
        for (; n < count; ++n) {
            const auto p = row[n], a = p >> 24;
            for (int shift : {16, 8, 0}) {
                const auto c = (p >> shift) & 255;
                *out++ = static_cast<std::uint8_t>(premultiply ? (c * a + 127) / 255 : c);
            }
            *out++ = static_cast<std::uint8_t>(a);
        }
    }
}

std::shared_ptr<Image> Raster::Mirror(const PixelView& src, bool horizontal) {
    const auto [w, h] = src.GetSize();
    auto dst = Allocate(src.GetSize());
    for (int y = 0; y < h; ++y) {
        const auto* row = src.Row(y);
        if (!horizontal) {
            std::copy_n(row, w, dst->Data() + (h-1-y)*w);
            continue;
        }
        auto* out = dst->Data() + y*w;
        int x = 0;
#if OFE_RASTER_SIMD
        for (; x+4 <= w; x += 4) {
            const auto v = Load4(row+w-x-4);
            Store4(out+x, __builtin_shufflevector(v,v,3,2,1,0));
        }
#endif
        std::reverse_copy(row, row+w-x, out+x);
    }
    return dst;
}

std::shared_ptr<Image> Raster::ChangeAlpha(const PixelView& src, int color, int alpha) {
    auto dst = Allocate(src.GetSize());
    // Fusion's RGB() stores red in the least significant byte.
    auto rgb = std::uint32_t(color);
    auto match = color == -1 ? src.Row(0)[0] & 0xffffffu
        : ((rgb & 255)<<16) | (rgb & 0xff00) | ((rgb>>16)&255);
    const std::size_t count = src.GetSize().width;
    for (int y = 0; y < src.GetSize().height; ++y) {
        auto* row = src.Row(y);
        auto* dest = dst->Data()+y*count;
        std::size_t n = 0;
#if OFE_RASTER_SIMD
        for (; n+4 <= count; n += 4) {
            const auto p = Load4(row+n), rgb = p & 0xffffffu;
            const auto keep = __builtin_convertvector(rgb != match, U32x4);
            const auto a = alpha == -1 ? p & 0xff000000u : U32x4{} + (std::uint32_t(alpha)<<24);
            Store4(dest+n, rgb | (a & keep));
        }
#endif
        for (; n < count; ++n) {
            auto p = row[n], value = p & 0xffffffu;
            dest[n] = value == match ? value : alpha == -1 ? p : value | (std::uint32_t(alpha)<<24);
        }
    }
    return dst;
}

namespace {
#if OFE_RASTER_SIMD
// Keep the first difference instead of two running sums. Unsigned wrap
// represents negative differences exactly modulo 2^32.
struct BlurState {
    U32x4 sum{}, delta{};
    void Start(unsigned pixel, int j, int radius) {
        auto v = Channels(pixel);
        sum += v * unsigned(radius + 1 - std::abs(j));
        delta += j <= 0 ? -v : v;
    }
    void Step(unsigned* out, unsigned first, unsigned mid, unsigned last,
              unsigned multiplier, int shift) {
        auto packed = __builtin_convertvector((sum*multiplier) >> shift, U8x4);
        std::memcpy(out, &packed, sizeof(packed));
        sum += delta;
        delta += Channels(first) + Channels(last) - (Channels(mid) << 1);
    }
};
#endif

// Fusion's separable StackBlur kernel on packed ARGB, including the alpha
// channel. Running sums give constant work per pixel even at radius 254.
void BlurPass(const PixelView& src, std::uint32_t* dst, int radius, bool vertical, int workers) {
    auto [w,h] = src.GetSize();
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
    const int stride = vertical ? w : 1;
#endif
    workers = std::min(lines,workers);
    auto process = [&](int worker) {
        for (int row = worker; row < lines; row += workers) {
#if OFE_RASTER_SIMD
            if (vertical) {
                BlurState states[block]{};
                const int start = row*block, count = std::min(w-start,block);
                for (int j = -radius; j <= radius+1; ++j) {
                    auto* input = src.Row(std::clamp(j,0,h-1))+start;
                    for (int i = 0; i < count; ++i) states[i].Start(input[i],j,radius);
                }
                for (int y = 0; y < h; ++y) {
                    auto* first = src.Row(std::max(y-radius,0))+start;
                    auto* mid = src.Row(std::min(y+1,h-1))+start;
                    auto* last = src.Row(std::min(y+radius+2,h-1))+start;
                    auto* out = dst+y*w+start;
                    for (int i = 0; i < count; ++i)
                        states[i].Step(out+i,first[i],mid[i],last[i],multiplier,shift);
                }
                continue;
            }
            BlurState state;
            auto* input = src.Row(row);
            auto* out = dst+row*w;
            for (int j = -radius; j <= radius+1; ++j)
                state.Start(input[std::clamp(j,0,w-1)],j,radius);
            auto edge = [&](int x) {
                state.Step(out+x,input[std::max(x-radius,0)],input[std::min(x+1,w-1)],
                           input[std::min(x+radius+2,w-1)],multiplier,shift);
            };
            int x = 0;
            for (; x < std::min(radius,w); ++x) edge(x);
            for (; x < w-radius-2; ++x)
                state.Step(out+x,input[x-radius],input[x+1],input[x+radius+2],multiplier,shift);
            for (; x < w; ++x) edge(x);
#else
            const int offset = vertical ? row : row*w;
            auto sample = [&](int x) {
                x = std::clamp(x,0,length-1);
                return vertical ? src.Row(x)[row] : src.Row(row)[x];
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
                dst[offset+x*stride] = result;
            }
#endif
        }
    };
    std::vector<std::thread> threads;
    threads.reserve(workers-1);
    int next = 1;
    try {
        for (; next < workers; ++next) threads.emplace_back(process,next);
    } catch (const std::system_error&) {
        for (; next < workers; ++next) process(next);
    }
    process(0);
    for (auto& thread : threads) thread.join();
}
}

std::shared_ptr<Image> Raster::StackBlur(const PixelView& src, int radius, float scale, int divide,
                                         std::span<std::uint32_t> scratch) {
    scale = std::max(1.f,scale);
    radius = std::clamp(radius,0,254);
    int cores = std::max(1,int(std::thread::hardware_concurrency()));
    int workers = divide == -1 ? cores : std::clamp(divide,1,cores);
    const auto [w,h] = src.GetSize();
    Size size{std::max(1,int(w/scale)),std::max(1,int(h/scale))};
    auto reduced = scale == 1 ? nullptr : Resize(src,size);
    const auto count = std::size_t(size.width)*size.height;
    std::unique_ptr<std::uint32_t[]> local;
    if (scratch.size() < count) {
        // The horizontal pass overwrites every pixel before the vertical pass.
        local.reset(new std::uint32_t[count]);
        scratch = {local.get(),count};
    }
    BlurPass(reduced ? PixelView(*reduced) : src,scratch.data(),radius,false,workers);
    auto result = reduced ? std::move(reduced) : Allocate(size);
    BlurPass({scratch.data(),size,size.width*4},result->Data(),radius,true,workers);
    local.reset();
    return scale == 1 ? result : Resize(*result,src.GetSize());
}

std::shared_ptr<Image> Raster::Perspective(const PixelView& src, const std::wstring& matrix,
                                                 int& hx, int& hy) {
    // Parse Fusion's {{a,b,c},{d,e,f},{g,h,i}} in the invariant locale.
    auto text = matrix;
    for (auto& c : text) if (c == L'{' || c == L'}' || c == L',') c = L' ';
    std::wistringstream input(text);
    input.imbue(std::locale::classic());
    double m[9];
    for (double& value : m) if (!(input >> value) || !std::isfinite(value)) return {};
    if (!(input >> std::ws).eof()) return {};
    const auto [a,b,c,d,e,f,g,h,i] = m;
    if (a == 1 && e == 1 && i == 1 && !b && !c && !d && !f && !g && !h) return {};
    // Homogeneous division cancels the inverse determinant.
    const double inverse[] = {e*i-f*h,c*h-b*i,b*f-c*e, f*g-d*i,a*i-c*g,c*d-a*f,
                              d*h-e*g,b*g-a*h,a*e-b*d};
    double det = a*inverse[0]+b*inverse[3]+c*inverse[6];
    if (!std::isfinite(det) || det == 0 || !i) return {};
    auto project = [](const double* mat, double x, double y) {
        double z = mat[6]*x+mat[7]*y+mat[8];
        return std::pair{(mat[0]*x+mat[1]*y+mat[2])/z,(mat[3]*x+mat[4]*y+mat[5])/z};
    };
    auto valid = [](double v) { return std::isfinite(v) && std::abs(v) <= INT32_MAX; };
    auto [w,height] = src.GetSize();
    double left = c/i, top = f/i, right = left, bottom = top;
    for (int y : {0,height}) for (int x : {0,w}) {
        if ((g*x+h*y+i)/i <= 0) return {}; // Horizon crosses the image.
        auto [u,v] = project(m,x,y);
        if (!valid(u) || !valid(v)) return {};
        left = std::min(left,u); right = std::max(right,u);
        top = std::min(top,v); bottom = std::max(bottom,v);
    }
    auto [hotX,hotY] = project(m,hx,hy);
    if (!valid(hotX) || !valid(hotY) || right-left > 32768 || bottom-top > 32768) return {};
    Size size{int(right-left),int(bottom-top)};
    auto result = Allocate(size);
    if (!result) return {};
    for (int y = 0; y < size.height; ++y) for (int x = 0; x < size.width; ++x) {
        auto [u,v] = project(inverse,double(int(left))+x,double(int(top))+y);
        if (std::isfinite(u) && std::isfinite(v))
            result->Data()[y*size.width+x] = src.Row(int(std::clamp(v,0.,height-1.)))[int(std::clamp(u,0.,w-1.))];
    }
    hx = int(hotX); hy = int(hotY);
    return result;
}
} // namespace ofe::graphics
