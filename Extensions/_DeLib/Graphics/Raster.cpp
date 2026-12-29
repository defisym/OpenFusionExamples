#include "Raster.h"
#include "StackBlur.h"
#include "BlurWorkers.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include "Projection.h"
#include <thread>
#include <type_traits>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace ofe::graphics {
using Image = PixelBuffer;
namespace {
using Byte = unsigned char;
#if OFE_RASTER_SIMD
using detail::U32x4;
using detail::U8x4;
using detail::Load4;
using detail::Store4;
using detail::ExpandBytes;
using D2 = double __attribute__((vector_size(16)));
using I2 = int __attribute__((vector_size(8)));
I2 ClampIndex(D2 q, int size) {
    D2 limit{double(size-1),double(size-1)};
    q = q > D2{} ? q : D2{};
    return __builtin_convertvector(q > limit ? limit : q,I2);
}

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

#endif

// Only touch borrowed memory in workers. All SDK calls stay on the caller.
template<class Row>
void Rows(Texture::Size b, Row row) {
#ifdef _WIN32
    const int count = std::min(b.height,1 + b.width*b.height / 65536);
    if (count == 1) {
        for (int y = 0; y < b.height; ++y) row(y);
        return;
    }
    // Use the system pool directly so the plugin needs neither OpenMP nor
    // the additional atomic-wait runtime brought in by parallel STL.
    struct Bands {
        Row& process;
        int height, count;
        std::atomic<int> next{0};
        void Run() {
            for (;;) {
                const int i = next.fetch_add(1,std::memory_order_relaxed);
                if (i >= count) return;
                const int end = (i+1)*height/count;
                for (int y = i*height/count; y < end; ++y) process(y);
            }
        }
        static void CALLBACK Worker(PTP_CALLBACK_INSTANCE, void* data, PTP_WORK) {
            static_cast<Bands*>(data)->Run();
        }
    } bands{row,b.height,count};
    const int workers = std::min(count,int(std::thread::hardware_concurrency()));
    auto work = workers > 1 ? CreateThreadpoolWork(Bands::Worker,&bands,nullptr) : nullptr;
    if (work) for (int i = 1; i < workers; ++i) SubmitThreadpoolWork(work);
    bands.Run();
    if (work) {
        WaitForThreadpoolWorkCallbacks(work,FALSE);
        CloseThreadpoolWork(work);
    }
#else
    for (int y = 0; y < b.height; ++y) row(y);
#endif
}

// Preserve Fusion's division by (a/255.0) and truncation for premultiplied
// images. A fully transparent pixel has no recoverable color.
using Unpremultiply = std::array<Byte,256*256>;
const Unpremultiply& ChannelTable() {
    static const auto table = [] {
        Unpremultiply values{};
        for (unsigned a = 1; a <= 255; ++a)
            for (unsigned v = 0; v <= 255; ++v)
                values[a*256+v] = Byte(std::min(255u,unsigned(v/(a/255.0))));
        return values;
    }();
    return table;
}

unsigned Key(std::uint32_t pixel, Byte a, const Byte* table) {
    if (!table) return pixel & 0xffffffu;
    const auto* row = table + unsigned(a)*256;
    return unsigned(row[pixel & 255]) | (unsigned(row[(pixel>>8) & 255]) << 8)
         | (unsigned(row[(pixel>>16) & 255]) << 16);
}

// Keep matrix parsing, inversion and hotspot policy with the caller.
// Both layouts use the same inverse mapping, edge clamp and truncation.
template<class Store>
void ProjectRow(Texture::Size src, int width, const double m[][3], int x0, double v, Store store) {
    int x = 0;
    auto dot = [&](int k, auto u) { return u*m[k][0] + v*m[k][1] + m[k][2]; };
#if OFE_RASTER_SIMD
    for (; x+2 <= width; x+=2) {
        D2 u{double(x0)+x,double(x0)+x+1};
        auto z = dot(2,u);
        auto px = dot(0,u)/z, py = dot(1,u)/z;
        auto sx = ClampIndex(px,src.width), sy = ClampIndex(py,src.height);
        for (int i=0; i<2; ++i)
            store(x+i,sx[i],sy[i],std::isfinite(px[i]) && std::isfinite(py[i]));
    }
#endif
    for (; x < width; ++x) {
        const double u = double(x0)+x, z = dot(2,u);
        const double px = dot(0,u)/z, py = dot(1,u)/z;
        auto index = [](double q, int size) { return q > 0 ? int(std::min(q,double(size-1))) : 0; };
        store(x,index(px,src.width),index(py,src.height),std::isfinite(px) && std::isfinite(py));
    }
}

// Fusion COLORREF stores red in the low byte. Resolve the first pixel before
// any in-place writes. Packed images ignore the high byte of an explicit key.
unsigned MatchColor(int color, unsigned first) {
    const unsigned c = unsigned(color);
    return color == -1 ? first & 0xffffffu : ((c & 255)<<16) | (c & 0xff00) | ((c >> 16)&255);
}

// Packed input produces a fresh row. Split input only changes its alpha plane.
template<class Pixel>
void KeyRow(const std::uint32_t* src, Pixel* dst, int width, unsigned match, int replacement) {
    constexpr bool packed = std::is_same_v<Pixel,std::uint32_t>;
    int x = 0;
#if OFE_RASTER_SIMD
    for (; x+4 <= width; x+=4) {
        auto p = Load4(src+x);
        auto rgb = p & 0xffffffu;
        auto keep = __builtin_convertvector(rgb != match,U32x4);
        auto a = U32x4{} + unsigned(replacement);
        if (replacement == -1) {
            if constexpr (packed) a = p >> 24;
            else a = ExpandBytes(dst+x);
        }
        if constexpr (packed) Store4(dst+x,rgb | ((a & keep)<<24));
        else {
            auto values = __builtin_convertvector(a & keep,U8x4);
            std::memcpy(dst+x,&values,sizeof values);
        }
    }
#endif
    for (; x < width; ++x) {
        const unsigned rgb = src[x] & 0xffffffu;
        unsigned a = packed ? src[x] >> 24 : dst[x];
        if (rgb == match) a = 0;
        else if (replacement != -1) a = unsigned(replacement);
        if constexpr (packed) dst[x] = rgb | (a<<24);
        else dst[x] = Byte(a);
    }
}
} // namespace

bool Raster::Project(const PixelView& src, PixelView& dst, const double m[3][3], int x0, int y0) noexcept {
    if (!m || !src.Valid() || !dst.Valid() || !dst.Writable() || dst.Mode() != AlphaMode::Separate
        || src.Row(0) == dst.Row(0) || src.AlphaRow(0) == dst.AlphaRow(0)) return false;
    Rows(dst.GetSize(),[&](int y) {
        ProjectRow(src.GetSize(),dst.GetSize().width,m,x0,double(y0)+y,[&](int x,int sx,int sy,bool finite) {
            const unsigned p = finite ? src.Read(sx,sy) : 0;
            dst.StoreBgrx(x,y,p,Byte(p >> 24));
        });
    });
    return true;
}

bool Raster::ChangeAlpha(PixelView& image, int color, int replacement, bool premultiplied) noexcept {
    if (!image.Valid() || !image.Writable() || image.Mode() != AlphaMode::Separate) return false;
    const auto* table = premultiplied ? ChannelTable().data() : nullptr;
    auto match = MatchColor(color,Key(image.Row(0)[0],image.AlphaRow(0)[0],table));
    if (color != -1) match |= unsigned(color) & 0xff000000u;
    Rows(image.GetSize(),[&](int y) {
        auto* alpha = image.AlphaRow(y);
        auto* row = image.Row(y);
        if (!table) return KeyRow(row,alpha,image.GetSize().width,match,replacement);
        // Only rescale changed pixels. Re-premultiplying the whole image
        // would darken every partially transparent pixel on each invocation.
        for (int x = 0; x < image.GetSize().width; ++x) {
            const unsigned old = alpha[x];
            const unsigned next = Key(row[x],alpha[x],table) == match ? 0 :
                (replacement == -1 ? old : Byte(replacement));
            if (old == next) continue;
            unsigned rgb = 0;
            if (old && next) for (int shift : {0,8,16}) {
                unsigned c = (row[x] >> shift) & 255;
                rgb |= std::min(next,(c*next + old/2)/old) << shift;
            }
            image.StoreBgrx(x,y,rgb,Byte(next));
        }
    });
    return true;
}

std::shared_ptr<Image> Raster::ChangeAlpha(const PixelView& src, int color, int alpha) {
    src.RequireValid();
    auto dst = Allocate(src.GetSize());
    const auto match = MatchColor(color,src.Row(0)[0]);
    const auto [w,h] = src.GetSize();
    for (int y=0; y<h; ++y) {
        auto* out = dst->Data()+y*w;
        if (src.Mode() == AlphaMode::Embedded) KeyRow(src.Row(y),out,w,match,alpha);
        else {
            for (int x=0; x<w; ++x) out[x] = src.Read(x,y);
            KeyRow(out,out,w,match,alpha);
        }
    }
    return dst;
}

// Sample in premultiplied space to avoid color fringes at transparent edges.
std::uint32_t Raster::Filter(const PixelView& src, double x, double y) {
    src.RequireValid();
    const auto [w,h] = src.GetSize();
    x = std::clamp(x - .5, 0., w - 1.);
    y = std::clamp(y - .5, 0., h - 1.);
    int x0 = int(x), y0 = int(y);
    double alpha = 0, channels[3]{};
    for (int j = 0; j <= 1; ++j) {
        for (int i = 0; i <= 1; ++i) {
            auto pixel = src.Read(std::min(x0+i,w-1),std::min(y0+j,h-1));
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
    src.RequireValid();
    auto dst = Allocate(size);
    if (!dst) return {};
    const auto [w,h] = src.GetSize();
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
            dst->Data()[y*size.width+x] = Filter(src,(x+.5)*w/size.width,(y+.5)*h/size.height);
    return dst;
}

bool Raster::ImportRgba(const PixelView& source, Image& dst, bool premultiplied, bool opaque) {
    if (!source.Valid() || source.Mode() != AlphaMode::Embedded || source.GetSize() != dst.GetSize())
        return false;
    const auto [w,h] = source.GetSize();
    for (int y=0; y<h; ++y) {
        const auto* row = source.Row(y);
        for (int x=0; x<w; ++x) {
            const auto p = row[x];
            const unsigned a = opaque ? 255u : p >> 24;
            auto channel = [&](int shift) {
                const auto c = (p >> shift) & 255;
                if (!premultiplied || a == 255) return c;
                return a ? std::min(255u,(c*255+a/2)/a) : 0u;
            };
            dst.Data()[y*w+x] = a<<24 | channel(0)<<16 | channel(8)<<8 | channel(16);
        }
    }
    return true;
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
    RequireValid();
    if (!out || capacity < std::size_t(size.width)*size.height*4) throw std::invalid_argument("Short RGBA buffer");
    const std::size_t count = size.width;
    for (int y = 0; y < size.height; ++y) {
        std::size_t n = 0;
#if OFE_RASTER_SIMD
        for (; mode == AlphaMode::Embedded && n + 4 <= count; n += 4, out += 16) {
            auto p = Load4(Row(y)+n);
            Store4(out, premultiply ? Convert(p) :
                (p & 0xff00ff00u) | ((p >> 16) & 255u) | ((p & 255u) << 16));
        }
#endif
        for (; n < count; ++n) {
            const auto p = Read(int(n),y), a = p >> 24;
            for (int shift : {16, 8, 0}) {
                const auto c = (p >> shift) & 255;
                *out++ = static_cast<std::uint8_t>(premultiply ? (c * a + 127) / 255 : c);
            }
            *out++ = static_cast<std::uint8_t>(a);
        }
    }
}

std::shared_ptr<Image> Raster::Mirror(const PixelView& src, bool horizontal) {
    src.RequireValid();
    const auto [w, h] = src.GetSize();
    auto dst = Allocate(src.GetSize());
    for (int y = 0; y < h; ++y) {
        const auto* row = src.Row(y);
        if (src.Mode() != AlphaMode::Embedded) {
            auto* out = dst->Data() + (horizontal ? y : h-1-y)*w;
            for (int x=0; x<w; ++x) out[horizontal ? w-1-x : x] = src.Read(x,y);
            continue;
        }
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

std::shared_ptr<Image> Raster::StackBlur(const PixelView& src, int radius, float scale, int divide,
                                         std::span<std::uint32_t> scratch) {
    src.RequireValid();
    scale = std::max(1.f,scale);
    radius = std::clamp(radius,0,254);
    const auto [w,h] = src.GetSize();
    Size size{std::max(1,int(w/scale)),std::max(1,int(h/scale))};
    const int workers = BlurWorkers(divide,size.width,size.height);
    auto reduced = scale == 1 ? nullptr : Resize(src,size);
    auto result = reduced ? reduced : Allocate(size);
    auto run = [&](const PixelView& input) {
        const int extra = input.Mode() == AlphaMode::Embedded ? 0 : std::min(workers,size.height);
        detail::Blur(size.width,size.height,radius,workers,scratch,extra,
            [&](int y, unsigned* row) -> const std::uint32_t* {
                if (!row) return input.Row(y);
                for (int x=0; x<size.width; ++x) row[x] = input.Read(x,y);
                return row;
            },
            [&](int x,int y,unsigned pixel) { result->Data()[y*size.width+x] = pixel; });
    };
    if (reduced) run(*reduced);
    else run(src);
    return scale == 1 ? result : Resize(*result,src.GetSize());
}

std::size_t Raster::BlurScratchSize(const PixelView& image, int workers) noexcept {
    if (!image.Valid() || !image.Writable() || image.Mode() == AlphaMode::Embedded) return 0;
    const auto [w,h] = image.GetSize();
    return std::size_t(w)*(h+std::min(h,BlurWorkers(workers,w,h)));
}

bool Raster::StackBlur(PixelView& image, int radius, int workers,
                              std::span<std::uint32_t> scratch) noexcept {
    if (!image.Valid() || !image.Writable() || image.Mode() == AlphaMode::Embedded) return false;
    const auto [w,h] = image.GetSize();
    radius = std::clamp(radius,0,254);
    if (!radius) return true;
    workers = BlurWorkers(workers,w,h);
    try {
        // Merge a single row per worker, preserving X and padding on writeback.
        detail::Blur(w,h,radius,workers,scratch,
            std::min(h,workers),[&](int y,unsigned* row) {
                const auto* src = image.Row(y);
                const auto* alpha = image.AlphaRow(y);
                int x = 0;
#if OFE_RASTER_SIMD
                for (; x+4 <= w; x+=4) {
                    auto a = alpha ? ExpandBytes(alpha+x) : U32x4{}+255u;
                    Store4(row+x,(Load4(src+x) & 0xffffffu) | (a<<24));
                }
#endif
                for (; x < w; ++x) {
                    unsigned a = alpha ? alpha[x] : 255u;
                    row[x] = (src[x] & 0xffffffu) | (a<<24);
                }
                return row;
            },
            [&](int x,int y,unsigned pixel) { image.StoreBgrx(x,y,pixel,Byte(pixel>>24)); });
        return true;
    } catch (...) {
        return false;
    }
}

std::shared_ptr<Image> Raster::Perspective(const PixelView& src, const std::wstring& matrix,
                                                 int& hx, int& hy) {
    src.RequireValid();
    Projection p;
    if (!PrepareProjection(src.GetSize(),matrix,hx,hy,p)) return {};
    const auto size = p.size;
    auto result = Allocate(size);
    if (!result) return {};
    for (int y=0; y<size.height; ++y)
        ProjectRow(src.GetSize(),size.width,p.inverse,p.left,double(p.top)+y,
            [&](int x,int sx,int sy,bool finite) {
                if (finite) result->Data()[y*size.width+x] = src.Read(sx,sy);
            });
    hx = p.hotX; hy = p.hotY;
    return result;
}
} // namespace ofe::graphics
