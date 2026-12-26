// Run against the original and candidate builds on the same Windows host.
// An external bitmap exercises glyphs and recursive remarks without a Fusion window.
#include "Common.h"
#include <cstdio>
#include <cstdlib>

#define Check(condition) do { if (!(condition)) { \
    fprintf(stderr, "Check failed at line %d, %s\n", __LINE__, #condition); \
    std::exit(1); \
} } while (false)

static LOGFONT TestFont() {
    LOGFONT font{};
    font.lfHeight = -24;
    font.lfWeight = FW_NORMAL;
    wcscpy_s(font.lfFaceName, L"Arial");
    return font;
}

static void RenderCase(GlobalData& data, const wchar_t* raw, const wchar_t* expected,
    size_t flags = FORMAT_IGNORE_DEFAULTFLAG, double ratio = 1) {
    NeoStr text(TestFont(), RGB(11, 123, 240), DT_LEFT, &data.ctx, &data.fontCache);
    text.SetAlign(DT_LEFT, false);
    text.GetFormat(raw, flags);
    Check(text.GetText() && std::wstring_view(text.GetText()) == expected);
    RECT rc{0, 0, 320, 160};
    const auto bounds = text.CalculateRange(&rc);
    Bitmap bitmap(320, 160, PixelFormat32bppARGB);
    {
        Graphics canvas(&bitmap);
        canvas.Clear(Color(0, 0, 0, 0));
        NeoStr::RenderOptions options;
        options.visibleRatio = ratio;
        options.UpdateRenderCallback(nullptr, [&] { return &canvas; });
        options.tagCallbackIndex = 0;
        int tags = 0;
        options.UpdateTagCallback([&](const auto& name, const auto& args) {
            Check(name == L"event" && args.size() == 2 && args[1] == L"two");
            ++tags;
        });
        text.RenderPerChar(&rc, options);
        Check(tags == (wcsstr(raw, L"[Tag") ? 1 : 0));
    }
    if (wcsstr(raw, L"[Trigger=test")) {
        const auto pos = text.GetCharPos(0);
        Check(text.OverlapTrigger(pos.x + 1, pos.y + 1, L"test") == 0);
        Check(text.GetCurrentTrigger(0).content == L"a,b");
    }
    unsigned hash = 2166136261u;
    int pixels = 0;
    for (int y = 0; y < 160; ++y) {
        for (int x = 0; x < 320; ++x) {
            Color pixel;
            Check(bitmap.GetPixel(x, y, &pixel) == Gdiplus::Ok);
            hash = (hash ^ pixel.GetValue()) * 16777619u;
            pixels += pixel.GetAlpha() != 0;
        }
    }
    Check(pixels > 0);
    printf("%ld %ld %ld %ld %d %08x\n", bounds.x, bounds.y, bounds.maxWidth,
        bounds.totalHeight, pixels, hash);
}

static void CompareMeasurements(NeoStrFontCacheGDIPlus& gdi) {
    NeoStrFontCacheGDIPlus plus(NeoStrFontCacheGDIPlus::Measurement::GDIPlus);
    plus.Alloc();
    long maxWidth = 0, maxHeight = 0, count = 0, widthSum = 0, heightSum = 0;
    for (auto name : {L"Arial", L"Times New Roman", L"Consolas", L"Microsoft YaHei"}) {
        for (int height : {14, 24, 36}) {
            for (int weight : {FW_NORMAL, FW_BOLD}) {
                auto font = TestFont();
                wcscpy_s(font.lfFaceName, name);
                font.lfHeight = -height;
                font.lfWeight = weight;
                for (const auto ch : std::wstring_view(L" AaWim0!.9")) {
                    const auto a = gdi.GetCharSizeWithCache(ch, font);
                    const auto b = plus.GetCharSizeWithCache(ch, font);
                    Check(b.width > 0 && b.height > 0);
                    const long dw = std::abs(a.width - b.width);
                    const long dh = std::abs(a.height - b.height);
                    widthSum += dw;
                    heightSum += dh;
                    maxWidth = (std::max)(maxWidth, dw);
                    maxHeight = (std::max)(maxHeight, dh);
                    ++count;
                }
                Check(plus.GetCharSizeWithCache(L'\n', font).width == 0);
                Check(!plus.GetCharSizeCacheItem(font).hdc);
            }
        }
    }
    fprintf(stderr, "%ld samples, mean absolute width/height delta %.3f/%.3f px, max %ld/%ld px\n",
        count, double(widthSum) / count, double(heightSum) / count, maxWidth, maxHeight);
    plus.Release();
}

// Use the real Fusion DIB implementation. Hardware upload and BlitEx require
// a Fusion display and are outside this host test.
static void CheckTextureTransfer() {
    NeoStrAdapterFusion::IConData icons;
    NeoStrAdapterFusion adapter(&icons);
    // Two pixels per row, four bytes of padding. Test both stride signs.
    const std::uint8_t pixels[] = {
        1, 2, 3, 4, 5, 6, 7, 8, 0, 0, 0, 0,
        9, 10, 11, 12, 13, 14, 15, 16, 0, 0, 0, 0
    };
    Check(!adapter.Submit({pixels, 2, 2, 7}));
    for (int stride : {12, -12}) {
        auto* first = stride < 0 ? pixels + 12 : pixels;
        Check(adapter.Submit({first, 2, 2, stride}));
        auto* surface = adapter.StagingSurface();
        for (int y = 0; y < 2; ++y) {
            COLORREF rgb{};
            Check(surface->GetPixel(0, y, rgb));
            auto* row = first + y * stride;
            Check(rgb == RGB(row[2], row[1], row[0]));
        }
        auto* alpha = surface->LockAlpha();
        Check(alpha && alpha[0] == first[3] && alpha[1] == first[7]);
        Check(alpha[surface->GetAlphaPitch()] == first[stride + 3]);
        surface->UnlockAlpha();
    }
    // The same source can occur at different sizes within one frame.
    auto* icon = CreateSurface(32, 2, 2);
    icon->CreateAlpha();
    icon->Fill(RGB(10, 20, 30));
    (*icons.pIConLib)[42] = icon;
    adapter.DrawIcon(42, 0, 0, 2, false);
    adapter.DrawIcon(42, 0, 0, 1, false);
    adapter.DrawIcon(42, 0, 0, 1, true);
    Check(icons.resizeCache.size() == 3);
}

struct Capture : NeoStrTextureSink {
    int count = 0;
    bool accept = false;
    bool Submit(const NeoStrTexture& frame) override {
        ++count;
        Check(frame.width == 100 && frame.height == 50);
        int visible = 0;
        for (int y = 0; y < frame.height; ++y) {
            auto* row = frame.pixels + y * frame.stride;
            for (int x = 0; x < frame.width; ++x) {
                auto* p = row + 4 * x;
                if (p[3] > 0) {
                    Check(p[2] > p[0] && p[3] <= 128);
                    ++visible;
                }
            }
        }
        Check(visible > 0);
        return accept;
    }
};

static void CheckSubmission() {
    NeoStrRendererGDIPlus renderer(TestFont(), nullptr, nullptr);
    Capture sink;
    for (bool accept : {false, true}) {
        sink.accept = accept;
        Check(renderer.Begin(100, 50));
        renderer.SelectFont(renderer.InitialStyle());
        renderer.Draw(L'X', 1, 2, 0x80ff0000, nullptr);
        Check(renderer.Submit(sink) == accept);
    }
    Check(sink.count == 2);
    Check(!renderer.Submit(sink));
    Check(!renderer.Begin(0, 50));
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    cSurface::InitializeSurfaces();
    CheckTextureTransfer();
    cSurface::FreeSurfaces();
    CheckSubmission();
    GlobalData data;
    CompareMeasurements(data.fontCache);
    RenderCase(data, L"A[B]B[I]C[/I]D[/B]E", L"ABCDE");
    RenderCase(data, L"[F=Times New Roman][Size=18]W[S=+3]i[/S][!]M", L"WiM");
    RenderCase(data, L"[Color=#80402010]A[C=255,0,0]B[/C]C[!]D", L"ABCD");
    RenderCase(data, L"[U]a[!U]b[StrikeOut]c[!S]d[!]e", L"abcde");
    RenderCase(data, L"[Trigger=test,a,b]Go[/Trigger][Tag=event, one, two]!", L"Go!");
    RenderCase(data, L"[Remark=2,[C=255,0,0]Hi]AB", L"AB");
    RenderCase(data, L"a\r\n[B]b\n[/B]c\tD", L"a\r\nb\nc\tD");
    RenderCase(data, L"A\\[B]x[unknown]Y[unfinished", L"A[B]xY");
    RenderCase(data, L"A\\[B]x[unknown]Y[unfinished", L"A[B]x[unknown]Y[unfinished", 0);
    RenderCase(data, L"[^=B][B]a[U]b[!^][!]c", L"abc");
    RenderCase(data, L"[Align=1][CharOffsetX=+0.2]hi[CharOffsetY=\\-0.1]A", L"hiA");
    RenderCase(data, L"A[ICon=1,2]B", L"A\x3000" L"B");
    RenderCase(data, L"[Shake=X,0.1,1,0.3]abcdef", L"abcdef", FORMAT_IGNORE_DEFAULTFLAG, 0.55);
    RenderCase(data, L"[^=U][unknown][B]A[!^]", L"[unknown]A", 0);
    RenderCase(data, L"A[Trigger=q]B[/Trigger]", L"AB[/Trigger]", 0);
    NeoStr text(TestFont(), 0, 0, &data.ctx, &data.fontCache);
    try {
        text.GetFormat(L"[B]ABC[/B]", FORMAT_IGNORE_DEFAULTFLAG, true,
            FORMAT_OPERATION_GetRawStringByFilteredStringLength, 2);
        Check(false);
    } catch (const NeoStrFormatException& e) {
        Check(e.GetFlag() == FORMAT_OPERATION_GetRawStringByFilteredStringLength);
        Check(std::wstring_view(text.GetRawText()) == L"[B]AB");
    }
    return 0;
}
