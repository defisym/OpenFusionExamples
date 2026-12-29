#include "Bitmap.h"
#include "Raster.h"
#include "StackBlur.h"
#include "BlurWorkers.h"
#include <array>
#include <cmath>
#include <cstring>
#include <thread>
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#if defined(OFE_BITMAP_REQUIRE_SIMD) && !OFE_RASTER_SIMD
#error Win32 SIMD bitmap kernels require clang-cl with SSE2 enabled
#endif

namespace ofe::graphics {
namespace {
using Byte = unsigned char;
bool Valid(Bitmap b) {
    if (!b.color || !PixelBuffer::Valid({b.width,b.height}) || (b.bytes != 3 && b.bytes != 4))
        return false;
    auto validPitch = [&](int pitch, int bytes) {
        auto span = std::abs(static_cast<long long>(pitch));
        return span >= b.width*bytes && span*b.height <= INT32_MAX;
    };
    return validPitch(b.pitch,b.bytes) && (!b.alpha || validPitch(b.alphaPitch,1));
}

// Only touch borrowed memory in workers. All SDK calls stay on the caller.
template<class Row>
void Rows(Bitmap b, Row row) {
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
}

unsigned Bgr(const Byte* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8) | (unsigned(p[2]) << 16);
}

#if OFE_RASTER_SIMD
using D2 = double __attribute__((vector_size(16)));
using I2 = int __attribute__((vector_size(8)));
using U4 = unsigned __attribute__((vector_size(16)));
using B4 = Byte __attribute__((vector_size(4)));

// Four unaligned BGRX pixels. The unused byte may contain arbitrary DC data.
U4 LoadBgrx(const Byte* p) {
    U4 pixels;
    std::memcpy(&pixels,p,sizeof pixels);
    return pixels & 0x00ffffffu;
}

U4 LoadAlpha(const Byte* p) {
    B4 alpha;
    std::memcpy(&alpha,p,sizeof alpha);
    return __builtin_convertvector(alpha,U4);
}

I2 ClampIndex(D2 q, int size) {
    D2 limit{double(size-1),double(size-1)};
    q = q > D2{} ? q : D2{};
    return __builtin_convertvector(q > limit ? limit : q,I2);
}
#endif

// Preserve Fusion's division by (a/255.0) and truncation for premultiplied
// images. A fully transparent pixel has no recoverable color.
using Unpremultiply = std::array<Byte,256*256>;
const Unpremultiply& ChannelTable() {
    static const auto table = [] {
        Unpremultiply values{};
        for (unsigned a = 1; a <= 255; ++a)
            for (unsigned v = 0; v <= 255; ++v)
                values[a*256+v] = Byte(unsigned(v/(a/255.0)));
        return values;
    }();
    return table;
}

unsigned Key(const Byte* p, Byte a, const Byte* table) {
    if (!table) return Bgr(p);
    const auto* row = table + unsigned(a)*256;
    return unsigned(row[p[0]]) | (unsigned(row[p[1]]) << 8) | (unsigned(row[p[2]]) << 16);
}
} // namespace

bool ProjectBitmap(Bitmap src, Bitmap dst, const double m[3][3], int x0, int y0) noexcept {
    if (!Valid(src) || !Valid(dst) || !src.alpha || !dst.alpha || !m) return false;
    Rows(dst,[&](int y) {
        auto* out = dst.color + y*dst.pitch;
        auto* alpha = dst.alpha + y*dst.alphaPitch;
        const double v = double(y0)+y;
        auto store = [&](int x, int sx, int sy) {
            std::memcpy(out+x*dst.bytes,src.color+sy*src.pitch+sx*src.bytes,3);
            alpha[x] = src.alpha[sy*src.alphaPitch+sx];
        };
        int x = 0;
#if OFE_RASTER_SIMD
        // Two inverse mappings in double precision. Keep the scalar evaluation
        // order so points adjacent to integer boundaries select the same pixel.
        for (; x+2 <= dst.width; x+=2) {
            D2 u{double(x0)+x,double(x0)+x+1};
            auto dot = [&](int k) { return u*m[k][0] + v*m[k][1] + m[k][2]; };
            auto z = dot(2);
            auto sx = ClampIndex(dot(0)/z,src.width);
            auto sy = ClampIndex(dot(1)/z,src.height);
            store(x,sx[0],sy[0]);
            store(x+1,sx[1],sy[1]);
        }
#endif
        for (; x < dst.width; ++x) {
            const double u = double(x0)+x;
            auto dot = [&](int k) { return u*m[k][0] + v*m[k][1] + m[k][2]; };
            auto z = dot(2);
            auto index = [](double q, int size) { return q > 0 ? int(std::min(q,double(size-1))) : 0; };
            store(x,index(dot(0)/z,src.width),index(dot(1)/z,src.height));
        }
    });
    return true;
}

bool KeyBitmap(Bitmap b, int colorRef, int replacement, bool premultiplied) noexcept {
    if (!Valid(b) || !b.alpha) return false;
    // COLORREF is 0x00BBGGRR. Resolve the first pixel before any workers write.
    const auto* table = premultiplied ? ChannelTable().data() : nullptr;
    unsigned c = unsigned(colorRef);
    const unsigned match = colorRef == -1 ? Key(b.color,b.alpha[0],table)
        : ((c & 255)<<16) | (c & 0xff00ff00u) | ((c >> 16)&255);
    Rows(b,[&](int y) {
        auto* p = b.color+y*b.pitch;
        auto* a = b.alpha+y*b.alphaPitch;
        int x = 0;
#if OFE_RASTER_SIMD
        if (b.bytes == 4 && !premultiplied) {
            for (; x+4 <= b.width; x+=4, p+=16) {
                auto keep = __builtin_convertvector(LoadBgrx(p) != match,U4);
                auto alpha = replacement == -1 ? LoadAlpha(a+x) : U4{}+unsigned(replacement);
                auto bytes = __builtin_convertvector(alpha & keep,B4);
                std::memcpy(a+x,&bytes,sizeof bytes);
            }
        }
#endif
        for (; x < b.width; ++x, p+=b.bytes) {
            if (Key(p,a[x],table) == match) a[x] = 0;
            else if (replacement != -1) a[x] = Byte(replacement);
        }
    });
    return true;
}

static std::size_t ScratchPixels(Bitmap b, int workers) noexcept {
    return std::size_t(b.width)*(b.height+std::min(b.height,workers));
}

std::size_t BlurScratchSize(Bitmap b, int workers) noexcept {
    return Valid(b) ? ScratchPixels(b,BlurWorkers(workers,b.width,b.height)) : 0;
}

bool BlurBitmap(Bitmap b, int radius, int workers, unsigned* scratch, std::size_t capacity) noexcept {
    if (!Valid(b)) return false;
    radius = std::clamp(radius,0,254);
    if (!radius) return true;
    workers = BlurWorkers(workers,b.width,b.height);
    try {
        const auto count = ScratchPixels(b,workers);
        std::unique_ptr<unsigned[]> local;
        if (!scratch || capacity < count) {
            local.reset(new unsigned[count]);
            scratch = local.get();
        }
        // Read BGR and the separate alpha plane during the horizontal pass.
        // The vertical pass writes back directly, preserving byte 4 and padding.
        detail::Blur(b.width,b.height,radius,workers,scratch,
            [&](int y,int worker) {
                auto* row = scratch+(b.height+worker)*b.width;
                const auto* src = b.color+y*b.pitch;
                const auto* alpha = b.alpha ? b.alpha+y*b.alphaPitch : nullptr;
                int x = 0;
#if OFE_RASTER_SIMD
                if (b.bytes == 4) {
                    for (; x+4 <= b.width; x+=4) {
                        auto a = alpha ? LoadAlpha(alpha+x) : U4{}+255u;
                        auto pixels = LoadBgrx(src+4*x) | (a<<24);
                        std::memcpy(row+x,&pixels,sizeof pixels);
                    }
                }
#endif
                for (; x < b.width; ++x) {
                    unsigned a = alpha ? alpha[x] : 255u;
                    row[x] = Bgr(src+x*b.bytes) | (a<<24);
                }
                return row;
            },
            [&](int x,int y,unsigned pixel) {
                std::memcpy(b.color+y*b.pitch+x*b.bytes,&pixel,3);
                if (b.alpha) b.alpha[y*b.alphaPitch+x] = Byte(pixel>>24);
            });
        return true;
    } catch (...) {
        return false;
    }
}
} // namespace ofe::graphics
