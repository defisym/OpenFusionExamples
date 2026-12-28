#include "NeoPicRaster.h"
#include <bit>
#include <sstream>
#include <thread>
#include <cstring>

// Both mobile toolchains use Clang. Request only baseline 128-bit operations
// for a target that already enables NEON or SSE2. No extra ISA flags needed.
#if !defined(NEOPIC_FORCE_SCALAR) && (defined(__clang__) || (defined(__GNUC__) && __GNUC__ >= 12)) && \
    (defined(__ARM_NEON) || defined(__SSE2__)) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define NEOPIC_SIMD 1
#else
#define NEOPIC_SIMD 0
#endif

namespace {
using Image = NeoPicPixels;
#if NEOPIC_SIMD
using U32x4 = std::uint32_t __attribute__((vector_size(16)));
using U8x4 = std::uint8_t __attribute__((vector_size(4)));

U32x4 Load4(const void* p) {
    U32x4 v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}
void Store4(void* p, U32x4 v) { std::memcpy(p, &v, sizeof(v)); }

// Round each 8-bit product exactly as (channel * alpha + 127) / 255.
U32x4 Premultiply(U32x4 channel, U32x4 alpha) {
    auto n = channel * alpha + 128u;
    return (n + (n >> 8)) >> 8;
}

U32x4 Channels(unsigned pixel) {
    U8x4 bytes;
    std::memcpy(&bytes, &pixel, sizeof(bytes));
    return __builtin_convertvector(bytes, U32x4);
}
#endif

// Sample in premultiplied space to avoid color fringes at transparent edges.
std::uint32_t Filter(const Image& src, double x, double y) {
    const auto [w,h] = src.GetSize();
    x = std::clamp(x - .5, 0., w - 1.);
    y = std::clamp(y - .5, 0., h - 1.);
    int x0 = int(x), y0 = int(y);
    double alpha = 0, channels[3]{};
    for (int j = 0; j <= 1; ++j) {
        for (int i = 0; i <= 1; ++i) {
            auto pixel = src.Data()[std::min(y0+j,h-1)*w + std::min(x0+i,w-1)];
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
}

void NeoPicRaster::WithTransformedBitmap(const NeoPicTexture& input, const Transform& t,
                                                  const BitmapCallback& callback) {
    int hx, hy;
    if (auto result = Transformed(input,t,hx,hy)) callback(*result,hx,hy);
}

std::shared_ptr<Image> NeoPicRaster::Transformed(const NeoPicTexture& input, const Transform& t,
                                                  int& hx, int& hy) {
    const auto& src = Native(input);
    const auto [w,h] = src.GetSize();
    const auto sx = std::abs(t.scaleX), sy = std::abs(t.scaleY);
    if (!sx || !sy) return {};
    hx = int(t.hotX * sx);
    hy = int(t.hotY * sy);
    const auto size = Bounds(t.Scaled(src.GetSize()), t.angle, hx, hy);
    auto dst = Allocate(size);
    if (!dst) return {};
    const auto rad = t.angle * std::numbers::pi / 180.;
    const auto c = std::cos(rad), s = std::sin(rad);
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            const auto dx = x + .5 - hx, dy = y + .5 - hy;
            const auto u = (c*dx - s*dy)/sx + t.hotX, v = (s*dx + c*dy)/sy + t.hotY;
            if (u < 0 || u >= w || v < 0 || v >= h) continue;
            dst->Data()[y * size.width + x] = t.resample ? Filter(src,u,v) : src.Data()[int(v)*w + int(u)];
        }
    }
    return dst;
}

std::shared_ptr<Image> NeoPicRaster::Resize(const Image& src, Size size) {
    auto dst = Allocate(size);
    if (!dst) return {};
    const auto [w,h] = src.GetSize();
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
            dst->Data()[y*size.width+x] = Filter(src,(x+.5)*w/size.width,(y+.5)*h/size.height);
    return dst;
}

bool NeoPicPixels::IsTransparent() const {
    std::size_t n = 0;
#if NEOPIC_SIMD
    for (; n + 4 <= pixels.size(); n += 4) {
        const auto a = Load4(Data()+n) >> 24;
        if (a[0] | a[1] | a[2] | a[3]) return false;
    }
#endif
    return std::none_of(pixels.begin()+n, pixels.end(), [](auto argb) { return argb >> 24; });
}

void NeoPicPixels::Upload(std::uint8_t* out, std::size_t capacity, bool premultiply) const {
    if (!out || capacity < pixels.size()*4) throw std::invalid_argument("Short RGBA buffer");
    std::size_t n = 0;
#if NEOPIC_SIMD
    for (; n + 4 <= pixels.size(); n += 4, out += 16) {
        auto p = Load4(Data()+n);
        auto r = (p >> 16) & 255u, g = (p >> 8) & 255u, b = p & 255u;
        const auto a = p >> 24;
        if (premultiply) {
            r = Premultiply(r,a);
            g = Premultiply(g,a);
            b = Premultiply(b,a);
        }
        Store4(out, r | (g << 8) | (b << 16) | (a << 24));
    }
#endif
    for (; n < pixels.size(); ++n) {
        const auto p = pixels[n], a = p >> 24;
        for (int shift : {16, 8, 0}) {
            const auto c = (p >> shift) & 255;
            *out++ = static_cast<std::uint8_t>(premultiply ? (c * a + 127) / 255 : c);
        }
        *out++ = static_cast<std::uint8_t>(a);
    }
}

NeoPicTextureHandle NeoPicRaster::Mirror(const NeoPicTexture& input, bool horizontal) {
    const auto& src = Native(input);
    const auto [w, h] = src.GetSize();
    auto dst = Allocate(src.GetSize());
    for (int y = 0; y < h; ++y) {
        const auto* row = src.Data() + y*w;
        if (!horizontal) {
            std::copy_n(row, w, dst->Data() + (h-1-y)*w);
            continue;
        }
        auto* out = dst->Data() + y*w;
        int x = 0;
#if NEOPIC_SIMD
        for (; x+4 <= w; x += 4) {
            const auto v = Load4(row+w-x-4);
            Store4(out+x, __builtin_shufflevector(v,v,3,2,1,0));
        }
#endif
        std::reverse_copy(row, row+w-x, out+x);
    }
    return dst;
}

std::shared_ptr<Image> NeoPicRaster::ChangeAlpha(const Image& src, int color, int alpha) {
    auto dst = Allocate(src.GetSize());
    // Fusion's RGB() stores red in the least significant byte.
    auto rgb = std::uint32_t(color);
    auto match = color == -1 ? src.Data()[0] & 0xffffffu
        : ((rgb & 255)<<16) | (rgb & 0xff00) | ((rgb>>16)&255);
    std::size_t n = 0;
#if NEOPIC_SIMD
    for (; n+4 <= src.pixels.size(); n += 4) {
        const auto p = Load4(src.Data()+n), rgb = p & 0xffffffu;
        const auto keep = __builtin_convertvector(rgb != match, U32x4);
        const auto a = alpha == -1 ? p & 0xff000000u : U32x4{} + (std::uint32_t(alpha)<<24);
        Store4(dst->Data()+n, rgb | (a & keep));
    }
#endif
    for (; n < src.pixels.size(); ++n) {
        auto p = src.Data()[n], value = p & 0xffffffu;
        dst->Data()[n] = value == match ? value : alpha == -1 ? p : value | (std::uint32_t(alpha)<<24);
    }
    return dst;
}

namespace {
// Fusion's separable StackBlur kernel on packed ARGB, including the alpha
// channel. Running sums give constant work per pixel even at radius 254.
void BlurPass(const Image& src, Image& dst, int radius, bool vertical, int workers) {
    auto [w,h] = src.GetSize();
    int lines = vertical ? w : h, length = vertical ? h : w, stride = vertical ? w : 1;
    const unsigned divisor = (radius+1)*(radius+1);
    const int shift = int(std::bit_width(divisor))+8;
    const unsigned multiplier = ((1u<<shift)+divisor-1)/divisor;
    workers = std::min(lines,workers);
    auto process = [&](int worker) {
        for (int row = worker; row < lines; row += workers) {
            const int offset = vertical ? row : row*w;
            auto sample = [&](int x) { return src.Data()[offset+std::clamp(x,0,length-1)*stride]; };
#if NEOPIC_SIMD
            // Four independent channel sums. Keep the scalar kernel's integer
            // multiplier, edge replication and rounding, including alpha.
            U32x4 sum{}, left{}, right{};
            for (int j = -radius; j <= radius+1; ++j) {
                const auto v = Channels(sample(j));
                sum += v * unsigned(radius+1-std::abs(j));
                if (j <= 0) left += v;
                else right += v;
            }
            for (int x = 0; x < length; ++x) {
                auto packed = __builtin_convertvector((sum*multiplier) >> shift, U8x4);
                std::memcpy(dst.Data()+offset+x*stride, &packed, sizeof(packed));
                auto mid = Channels(sample(x+1));
                sum += right-left;
                left += mid-Channels(sample(x-radius));
                right += Channels(sample(x+radius+2))-mid;
            }
#else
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
                dst.Data()[offset+x*stride] = result;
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

std::shared_ptr<Image> NeoPicRaster::StackBlur(const Image& src, int radius, float scale, int divide) {
    scale = std::max(1.f,scale);
    radius = std::clamp(radius,0,254);
    int cores = std::max(1,int(std::thread::hardware_concurrency()));
    int workers = divide == -1 ? cores : std::clamp(divide,1,cores);
    const auto [w,h] = src.GetSize();
    Size size{std::max(1,int(w/scale)),std::max(1,int(h/scale))};
    auto reduced = scale == 1 ? nullptr : Resize(src,size);
    auto tmp = Allocate(size);
    BlurPass(reduced ? *reduced : src,*tmp,radius,false,workers);
    auto result = reduced ? std::move(reduced) : Allocate(size);
    BlurPass(*tmp,*result,radius,true,workers);
    tmp.reset();
    return scale == 1 ? result : Resize(*result,src.GetSize());
}

std::shared_ptr<Image> NeoPicRaster::Perspective(const Image& src, const std::wstring& matrix,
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
            result->Data()[y*size.width+x] = src.Data()[int(std::clamp(v,0.,height-1.))*w+int(std::clamp(u,0.,w-1.))];
    }
    hx = int(hotX); hy = int(hotY);
    return result;
}
