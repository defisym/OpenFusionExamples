// Run against the original and candidate builds on the same Windows host.
// An external bitmap exercises glyphs and recursive remarks without a Fusion window.
#include "Common.h"
#include <cstdio>
#include <cstdlib>

// Both mobile adapters decode the Win32 Unicode EDITDATA v1 payload.
static_assert(KCX_CURRENT_VERSION == 1);
static_assert(offsetof(EDITDATA, swidth) - sizeof(extHeader) == 0);
static_assert(offsetof(EDITDATA, sheight) - sizeof(extHeader) == 2);
static_assert(offsetof(EDITDATA, dwColor) - sizeof(extHeader) == 4);
static_assert(offsetof(EDITDATA, dwAlignFlags) - sizeof(extHeader) == 8);
static_assert(offsetof(EDITDATA, logFont) - sizeof(extHeader) == 12);
static_assert(offsetof(EDITDATA, nRowSpace) - sizeof(extHeader) == 120);
static_assert(offsetof(EDITDATA, nColSpace) - sizeof(extHeader) == 124);
static_assert(offsetof(EDITDATA, bClip) - sizeof(extHeader) == 131);
static_assert(offsetof(EDITDATA, borderOffsetX) - sizeof(extHeader) == 132);
static_assert(offsetof(EDITDATA, borderOffsetY) - sizeof(extHeader) == 134);
static_assert(offsetof(EDITDATA, bVerticalAlignOffset) - sizeof(extHeader) == 136);
static_assert(offsetof(EDITDATA, hotSpotPos) - sizeof(extHeader) == 140);
static_assert(offsetof(EDITDATA, hotSpotX) - sizeof(extHeader) == 144);
static_assert(offsetof(EDITDATA, hotSpotY) - sizeof(extHeader) == 148);
static_assert(offsetof(EDITDATA, iConOffsetX) - sizeof(extHeader) == 152);
static_assert(offsetof(EDITDATA, iConOffsetY) - sizeof(extHeader) == 156);
static_assert(offsetof(EDITDATA, iConScale) - sizeof(extHeader) == 160);
static_assert(offsetof(EDITDATA, bIConResample) - sizeof(extHeader) == 164);
static_assert(offsetof(EDITDATA, filterFlags) - sizeof(extHeader) == 168);
static_assert(offsetof(EDITDATA, bIConGlobal) - sizeof(extHeader) == 172);
static_assert(offsetof(EDITDATA, bIConForceUpdate) - sizeof(extHeader) == 173);
static_assert(offsetof(EDITDATA, tabSize) - sizeof(extHeader) == 174);
static_assert(offsetof(EDITDATA, bTabEM) - sizeof(extHeader) == 175);
static_assert(offsetof(EDITDATA, remarkOffsetX) - sizeof(extHeader) == 176);
static_assert(offsetof(EDITDATA, remarkOffsetY) - sizeof(extHeader) == 180);
static_assert(offsetof(EDITDATA, bClipToObject) - sizeof(extHeader) == 184);
static_assert(offsetof(EDITDATA, pText) - sizeof(extHeader) == 228);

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
        Check(text.GetCurrentTrigger(0).content == U"a,b");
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
static void CheckBitmapTransfer() {
    NeoStrAdapterFusion::IConData icons;
    NeoStrAdapterFusion adapter(&icons);
    // Two pixels per row, four bytes of padding. Test both stride signs.
    std::uint8_t pixels[] = {
        1, 2, 3, 4, 5, 6, 7, 8, 0, 0, 0, 0,
        9, 10, 11, 12, 13, 14, 15, 16, 0, 0, 0, 0
    };
    for (int stride : {12, -12}) {
        auto* first = stride < 0 ? pixels + 12 : pixels;
        Bitmap frame(2, 2, stride, PixelFormat32bppARGB, first);
        Check(frame.GetLastStatus() == Gdiplus::Ok);
        const Gdiplus::Rect bounds(0, 0, 2, 2);
        BitmapData lock{};
        Check(frame.LockBits(&bounds, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &lock) == Gdiplus::Ok);
        Check(!adapter.Submit(frame));
        Check(frame.UnlockBits(&lock) == Gdiplus::Ok);
        Check(adapter.Submit(frame));
        // The adapter must not retain the lock or the borrowed bitmap.
        Check(frame.LockBits(&bounds, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &lock) == Gdiplus::Ok);
        Check(frame.UnlockBits(&lock) == Gdiplus::Ok);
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

// Exercise the same no-blit path as Fusion Get Char X/Y without a GPU.
static void CheckScrollCoordinates() {
    NeoStrAdapterFusion adapter;
    Bitmap bitmap(80, 120, PixelFormat32bppARGB);
    Check(adapter.Submit(bitmap));
    RECT bounds{0, 0, 20, 30};
    NeoStrAdapterFusion::BlitOptions opt;
    opt.bNoBlit = true;
    opt.bScroll = true;
    opt.scrollCoefX = 0.25f;
    opt.scrollCoefY = 0.25f;
    adapter.BlitResult(nullptr, &bounds, opt, 4, 6, 11);
    Check(opt.scrollOffsetX == 20 && opt.scrollOffsetY == 41);
    // The same crop with a different layout origin changes only Y.
    adapter.BlitResult(nullptr, &bounds, opt, 4, 6, -8);
    Check(opt.scrollOffsetX == 20 && opt.scrollOffsetY == 22);
    opt.scrollCoefY = 0;
    adapter.BlitResult(nullptr, &bounds, opt, 4, 6, 11);
    Check(opt.scrollOffsetY == 11);
    opt.scrollCoefY = -0.125f;
    adapter.BlitResult(nullptr, &bounds, opt, 4, 6, 11);
    Check(opt.scrollOffsetY == 5); // crop clamped to zero, minus border plus layout
    opt.bScroll = false;
    adapter.BlitResult(nullptr, &bounds, opt, 4, 6, 30);
    Check(opt.scrollCoefX == 0 && opt.scrollCoefY == -0.25f);
}

struct Capture : NeoStrFrameSink<Bitmap> {
    int count = 0;
    bool accept = false;
    NeoStrAdapterFusion adapter;

    bool Submit(Bitmap& frame) override {
        ++count;
        Check(frame.GetWidth() == 100 && frame.GetHeight() == 50);
        if (!accept) return false;
        Check(adapter.Submit(frame));
        auto* surface = adapter.StagingSurface();
        auto* alpha = surface->LockAlpha();
        Check(alpha);
        int visible = 0;
        for (int y = 0; y < 50; ++y) {
            for (int x = 0; x < 100; ++x) {
                Color pixel;
                Check(frame.GetPixel(x, y, &pixel) == Gdiplus::Ok);
                Check(alpha[y * surface->GetAlphaPitch() + x] == pixel.GetAlpha());
                if (pixel.GetAlpha() > 0) {
                    Check(pixel.GetR() > pixel.GetB() && pixel.GetAlpha() <= 128);
                    ++visible;
                }
            }
        }
        surface->UnlockAlpha();
        Check(visible > 0);
        return true;
    }
};

static void CheckSubmission() {
    Capture sink;
    NeoStrRendererGDIPlus renderer(sink, TestFont(), nullptr, nullptr);
    for (bool accept : {false, true}) {
        sink.accept = accept;
        Check(renderer.Begin(100, 50));
        renderer.SelectFont(renderer.InitialStyle());
        renderer.Draw(U'X', 1, 2, 0x80ff0000, nullptr);
        Check(renderer.Submit() == accept);
    }
    Check(sink.count == 2);
    Check(!renderer.Submit());
    Check(!renderer.Begin(0, 50));
}

// Exercise the built extension's actual jump tables. Only the Fusion parameter
// callbacks are simulated. Use strict filtering so unknown tags remain visible.
static const wchar_t* input;
static long prefixLength;

static long WINAPI ReadString(headerObject*, WPARAM, LPARAM) {
    return reinterpret_cast<long>(input);
}

static long WINAPI ReadNumber(headerObject*, WPARAM, LPARAM) {
    return std::exchange(prefixLength, 0);
}

#include "NeoStrFontFolder.h"

static const wchar_t* fontKey;
static long WINAPI ReadFontParameter(headerObject*, WPARAM, LPARAM) {
    return reinterpret_cast<long>(std::exchange(input, fontKey));
}

static long WINAPI ReadFontExpression(headerObject*, WPARAM type, LPARAM) {
    return type == TYPE_STRING ? reinterpret_cast<long>(fontKey) : prefixLength;
}

static void CheckFontAction(HMODULE module, const wchar_t* sample) {
    namespace fs = std::filesystem;
    wchar_t windows[MAX_PATH]{};
    Check(GetWindowsDirectoryW(windows, MAX_PATH));
    const auto fonts = fs::path(windows) / L"Fonts";
    NeoStrFontFolder folder(fonts / "arial.ttf");
    const auto& dir = folder.path;
    Check(fs::copy_file(fonts / "arialbd.ttf", dir / "bold.TTF"));
    Check(NeoStrFontCache::GetFontNamesFromFile(dir / "invalid.ttc").empty());
    Check(NeoStrFontCache::GetFontNamesFromMemory("OTTO", 4).empty());
    if (fs::exists(fonts / "msyh.ttc")) {
        const auto names = NeoStrFontCache::GetFontNamesFromFile(fonts / "msyh.ttc");
        Check(names.size() > 1 && names[0].HasName(L"Microsoft YaHei"));
    }

    using GetInfo = short (WINAPI*)(mv*, fpKpxRunInfos);
    using Action = short (WINAPI*)(LPRDATA, long, long);
    const auto getInfo = reinterpret_cast<GetInfo>(GetProcAddress(module, "GetRunObjectInfos"));
    kpxRunInfos info{};
    Check(getInfo && getInfo(nullptr, &info));
    const auto embed = reinterpret_cast<Action*>(info.actions)[ACT_ACTION_EF];
    wchar_t label[128]{};
    Check(embed && LoadStringW(module, M_FONT_SOURCE, label, 128) > 0);
    auto runtime = std::make_unique<RunHeader>();
    auto& callbacks = runtime->rh4.rh4KpxFunctions;
    callbacks[RFUNCTION_GETPARAM].routine = ReadFontParameter;
    callbacks[RFUNCTION_GETPARAM1].routine = ReadString;
    callbacks[RFUNCTION_GETPARAM2].routine = ReadFontExpression;
    GlobalData data;
    RUNDATA object{};
    object.rHo.hoAdRunHeader = runtime.get();
    object.rHo.hoNumNext = -1;
    object.logFont = TestFont();
    object.pData = &data;
    objectsList list{};
    list.oblOffset = &object.rHo;
    objInfoList oi{};
    runtime->rhObjectList = &list;
    runtime->rhOiList = &oi;
    runtime->rhNumberOi = 1;
    auto& cache = data.fontCache;
    auto run = [&](const fs::path& path, const wchar_t* key, size_t expected, bool changed) {
        object.bFontChanged = false;
        input = path.c_str();
        fontKey = key;
        Check(embed(&object, 0, 0) == 0);
        Check(cache.embedFontList.size() == expected && object.bFontChanged == changed);
    };
    using Expression = long (WINAPI*)(LPRDATA, long);
    const auto family = reinterpret_cast<Expression*>(info.expressions)[EXP_EXPRESSION_GFN];
    std::wstring result;
    object.pExpRet = &result;
    auto name = [&](const fs::path& file, const wchar_t* key, long index) {
        input = file.c_str();
        fontKey = key;
        prefixLength = index;
        return std::wstring(reinterpret_cast<const wchar_t*>(family(&object, 0)));
    };
    Check(name(dir / "copy.ttf", L"", 0) == L"Arial");
    Check(name(dir / "broken.otf", L"", 0).empty());
    Check(name(dir / "copy.ttf", L"", -1).empty());
    run({}, L"", 0, false);
    run(dir / "missing", L"", 0, false);
    cache.GetCharSizeWithCache(U'A', object.logFont);
    cache.GetFontPointerWithCache(object.logFont);
    run(dir, L"", 2, true);
    Check(cache.pCharSzCacheWithFont->empty() && cache.pFontCache->empty());
    Check(cache.FontEmbed(L"Arial") && cache.FontEmbed(L"Arial Bold"));
    run(dir, L"", 2, false);
    run(dir / "copy.ttf", L"", 2, false);
    cache.Alloc();
    {
        wcscpy_s(object.logFont.lfFaceName, L"Consolas");
        NeoStr text(object.logFont, 0, 0, &data.ctx, &cache);
        text.GetFormat(L"A[F=Arial]B");
        object.pNeoStr = &text;
        run(dir / "other.dat", L"", 1, true);
        object.pNeoStr = nullptr;
        object.logFont = TestFont();
    }
    cache.Alloc();

    if (fs::exists(fonts / "msyh.ttc")) {
        wcscpy_s(object.logFont.lfFaceName, L"Microsoft YaHei");
        const auto faces = NeoStrFontCache::GetFontNamesFromFile(fonts / "msyh.ttc");
        Check(name(fonts / "msyh.ttc", L"", long(faces[0].FamilyNames.size())) == faces[1].FamilyNames.front());
        run(fonts / "msyh.ttc", L"", faces.size(), true);
        cache.Alloc();
        object.logFont = TestFont();
    }

    // Encrypted assets need not use a font extension. A bad entry must
    // not stop later files. Access the collection after decryption ends.
    const auto packed = dir / "packed";
    Check(fs::create_directory(packed));
    std::ofstream(packed / "broken.bin") << "invalid";
    Encryption font;
    font.GenerateKey(L"test");
    Check(font.OpenFile((fonts / "arial.ttf").c_str()) && font.Encrypt());
    Check(font.SaveFile((packed / "face.bin").c_str(), false));
    Check(name(packed / "face.bin", L"test", 0) == L"Arial");
    Check(name(packed / "face.bin", L"wrong", 0).empty());
    run(packed, L"wrong", 0, false);
    run(packed, L"test", 1, true);
    run(packed, L"test", 1, false);
    Check(cache.GetFontPointerWithCache(object.logFont)->GetLastStatus() == Gdiplus::Ok);
    Check(cache.GetCharSizeWithCache(U'A', object.logFont).width > 0);

    // SetoFont is the private Japanese font shipped with the NeoStr example.
    // Exercise both measurement policies through collection destruction.
    cache.Alloc();
    const auto custom = dir / "sample";
    Check(fs::create_directory(custom));
    Check(fs::copy_file(sample, custom / "example.ttf"));
    wcscpy_s(object.logFont.lfFaceName, L"SetoFont");
    auto draw = [&](NeoStrFontCacheGDIPlus& fonts) {
        Check(fonts.FontEmbed(L"SetoFont") && fonts.FontEmbed(L"\u702c\u6238\u30d5\u30a9\u30f3\u30c8"));
        const auto& item = fonts.GetCharSizeCacheItem(object.logFont);
        Check(item.tm.tmHeight > 0);
        if (item.hdc) {
            wchar_t selected[LF_FACESIZE]{};
            Check(GetTextFaceW(item.hdc, LF_FACESIZE, selected) && fonts.FontEmbed(selected));
        }
        NeoStr text(object.logFont, 0, 0, &data.ctx, &fonts);
        text.GetFormat(L"\u6708\u5149");
        RECT box{0, 0, 160, 80};
        const auto bounds = text.CalculateRange(&box);
        Check(bounds.maxWidth > 0 && bounds.totalHeight > 0);
        Bitmap bmp(160, 80, PixelFormat32bppARGB);
        Graphics gfx(&bmp);
        gfx.Clear(Gdiplus::Color(0, 0, 0, 0));
        NeoStr::RenderOptions options;
        options.UpdateRenderCallback(nullptr, [&] { return &gfx; });
        text.RenderPerChar(&box, options);
        int ink = 0;
        for (int y = 0; y < 80; ++y) for (int x = 0; x < 160; ++x) {
            Gdiplus::Color pixel;
            bmp.GetPixel(x, y, &pixel);
            ink += pixel.GetAlpha() != 0;
        }
        Check(ink > 10);
        // File and memory fonts can differ slightly at antialiased edges.
        // Their layout must agree within the same measurement policy.
        return std::pair{bounds.maxWidth, bounds.totalHeight};
    };
    run(custom, L"", 1, true);
    const auto plain = draw(cache);
    cache.Alloc();
    Check(font.OpenFile(sample) && font.Encrypt());
    Check(font.SaveFile((packed / "face.bin").c_str(), false));
    run(packed, L"test", 1, true);
    Check(draw(cache) == plain);
    cache.Alloc();

    NeoStrFontCacheGDIPlus plus(NeoStrFontCacheGDIPlus::Measurement::GDIPlus);
    plus.Alloc();
    Check(plus.EmbedFontFromFile(sample));
    const auto measured = draw(plus);
    plus.Alloc();
    Check(plus.EmbedFontFromMemory(reinterpret_cast<const char*>(font.GetInputData()), font.GetInputDataLength()));
    Check(draw(plus) == measured);
    plus.Release();
    std::fprintf(stderr, "Fusion font files, folders, styles, decryption and refresh passed\n");
}

static void CheckLogicalSizes(HMODULE module, GlobalData& data) {
    using Gdi = NeoStrRendererGDIPlus;
    for (int dpi : {96, 120, 144, 168, 192, 216, 240, 288}) {
        for (int points = 1; points <= 96; ++points) {
            auto native = TestFont();
            native.lfHeight = -MulDiv(points, dpi, 72);
            const auto logical = Gdi::FromFusion(native, dpi);
            Check(logical.lfHeight == -MulDiv(points, 96, 72));
            Check(Gdi::ToFusion(logical, dpi).lfHeight == native.lfHeight);
        }
        auto base = TestFont();
        base.lfHeight = -MulDiv(11, dpi, 72);
        NeoStr text(Gdi::FromFusion(base, dpi), 0, 0, &data.ctx, &data.fontCache);
        Check(text.GetFontSize(11) == -15);
        text.GetFormat(L"A[Size=11]A[/Size]A[Size=+2]A");
        RECT rect{0, 0, 500, 100};
        text.CalculateRange(&rect);
        Bitmap bitmap(500, 100, PixelFormat32bppARGB);
        Graphics canvas(&bitmap);
        NeoStr::RenderOptions options;
        options.UpdateRenderCallback(nullptr, [&] { return &canvas; });
        text.RenderPerChar(&rect, options);
        const auto origin = text.GetCharPos(0).x;
        const auto advance = text.GetCharPos(1).x - origin;
        Check(advance > 0 && text.GetCharPos(2).x == origin + 2 * advance);
        Check(text.GetCharPos(3).x == origin + 3 * advance);
    }

    using GetRuntime = void (WINAPI*)(LPRDATA, LOGFONT*);
    using SetRuntime = void (WINAPI*)(LPRDATA, LOGFONT*, RECT*);
    using EditFont = BOOL (WINAPI*)(LPMV, LPEDATA, LOGFONT*, LPTSTR, UINT);
    using SetEditor = BOOL (WINAPI*)(LPMV, LPEDATA, LOGFONT*, LPCTSTR);
    const auto get = reinterpret_cast<GetRuntime>(GetProcAddress(module, "GetRunObjectFont"));
    const auto set = reinterpret_cast<SetRuntime>(GetProcAddress(module, "SetRunObjectFont"));
    const auto getEdit = reinterpret_cast<EditFont>(GetProcAddress(module, "GetTextFont"));
    const auto setEdit = reinterpret_cast<SetEditor>(GetProcAddress(module, "SetTextFont"));
    Check(get && set && getEdit && setEdit);
    auto native = TestFont();
    native.lfHeight = -MulDiv(11, Gdi::ScreenDpi(), 72);
    EDITDATA edit{};
    RUNDATA runtime{};
    LOGFONT roundTrip{};
    Check(setEdit(nullptr, &edit, &native, nullptr));
    Check(edit.logFont.lfHeight == -15);
    Check(getEdit(nullptr, &edit, &roundTrip, nullptr, 0));
    Check(roundTrip.lfHeight == native.lfHeight);
    set(&runtime, &native, nullptr);
    Check(runtime.bFontChanged && runtime.logFont.lfHeight == -15);
    get(&runtime, &roundTrip);
    Check(roundTrip.lfHeight == native.lfHeight);
}

static void CheckFormatAction(HMODULE module, GlobalData& data) {
    using GetInfo = short (WINAPI*)(mv*, fpKpxRunInfos);
    using GetCode = short (WINAPI*)(mv*, short);
    using GetAction = LPINFOEVENTSV2 (WINAPI*)(mv*, short);
    const auto getInfo = reinterpret_cast<GetInfo>(GetProcAddress(module, "GetRunObjectInfos"));
    const auto getCode = reinterpret_cast<GetCode>(GetProcAddress(module, "GetActionCodeFromMenu"));
    const auto getAction = reinterpret_cast<GetAction>(GetProcAddress(module, "GetActionInfos"));
    kpxRunInfos info{};
    Check(getInfo && getCode && getAction && getInfo(nullptr, &info));
    Check(info.numOfActions == ACT_LAST && ACT_ACTION_DEFINEFORMAT == 34);
    for (short code = 0; code < ACT_LAST; ++code) {
        Check(getCode(nullptr, 25000 + code) == code);
    }
    const auto action = getAction(nullptr, ACT_ACTION_DEFINEFORMAT);
    Check(action && action->nParams == 1);
    const auto params = reinterpret_cast<const short*>(action + 1);
    Check(params[0] == PARAM_EXPSTRING && params[1] == M_FORMAT_DEFINITION);
    wchar_t label[128]{};
    Check(LoadStringW(module, M_FORMAT_DEFINITION, label, 128) > 0);
    const auto menu = LoadMenuW(module, MAKEINTRESOURCEW(MN_ACTIONS));
    Check(menu && GetMenuStringW(menu, IDMN_ACTION_DEFINEFORMAT, label, 128, MF_BYCOMMAND) > 0);
    DestroyMenu(menu);

    auto runtime = std::make_unique<RunHeader>();
    auto& callbacks = runtime->rh4.rh4KpxFunctions;
    callbacks[RFUNCTION_GETPARAM].routine = ReadString;
    callbacks[RFUNCTION_GETPARAM1].routine = ReadString;
    callbacks[RFUNCTION_GETPARAM2].routine = ReadNumber;
    NeoStrFormatDefinitions formats;
    std::wstring result;
    RUNDATA object{};
    object.rHo.hoAdRunHeader = runtime.get();
    object.pFormats = &formats;
    object.pData = &data;
    object.logFont = TestFont();
    object.pExpRet = &result;
    using Action = short (WINAPI*)(LPRDATA, long, long);
    using Expression = long (WINAPI*)(LPRDATA, long);
    const auto define = reinterpret_cast<Action*>(info.actions)[ACT_ACTION_DEFINEFORMAT];
    const auto expressions = reinterpret_cast<Expression*>(info.expressions);
    input = L"Title=[Size=20][B][C=#FFFF8000]";
    Check(define && define(&object, 0, 0) == 0 && object.bStrChanged);
    input = L"[Title]ABC[/Title]";
    expressions[EXP_EXPRESSION_GFS](&object, 0);
    Check(result == L"ABC");
    prefixLength = 2;
    expressions[EXP_EXPRESSION_GRSBFSL](&object, 0);
    Check(result == L"[Title]AB");

    // Recreating the display object with another font preserves local formats.
    for (const int height : {-18, -24}) {
        object.logFont.lfHeight = height;
        NeoStr text(object.logFont, 0, 0, &data.ctx, &data.fontCache, &data.iconData, &formats);
        text.GetFormat(input, 0);
        Check(std::wstring_view(text.GetText()) == L"ABC");
    }
    NeoStr other(TestFont(), 0, 0, &data.ctx, &data.fontCache);
    other.GetFormat(input, 0);
    Check(std::wstring_view(other.GetText()) == input);

    input = L"\U0001f680=[B]";
    define(&object, 0, 0);
    input = L"[\U0001f680]A\U0001f600[/\U0001f680]Z";
    expressions[EXP_EXPRESSION_GFS](&object, 0);
    Check(result == L"A\U0001f600Z");
    for (const long count : {2, 3}) {
        prefixLength = count;
        expressions[EXP_EXPRESSION_GRSBFSL](&object, 0);
        Check(result == L"[\U0001f680]A\U0001f600");
    }
    prefixLength = 4;
    expressions[EXP_EXPRESSION_GRSBFSL](&object, 0);
    Check(result == input);
    input = L"\\[\U0001f600Z";
    prefixLength = 1;
    expressions[EXP_EXPRESSION_GRSBFSL](&object, 0);
    Check(result == L"\\[");
}

static void CheckUnicode(GlobalData& data) {
    NeoStr text(TestFont(), 0, 0, &data.ctx, &data.fontCache);
    const std::wstring raw = L"A[B]\U0001f600[/B]\U00020000[Tag=\U0001f680,\U00020000]Z";
    text.GetFormat(raw.c_str());
    Check(std::wstring_view(text.GetText()) == L"A\U0001f600\U00020000Z");
    Check(text.SourceOffset(0) == 0 && text.SourceOffset(1) == 4 && text.SourceOffset(2) == 10);
    Check(text.SourceOffset(3) == raw.find(L'Z') && text.SourceOffset(4) == raw.size());
    Check(text.SourceOffset(5) == std::wstring::npos);
    Check(text.RawPrefix(0).empty() && text.RawPrefix(2) == L"A[B]\U0001f600");
    Check(text.RawPrefix(3) == text.RawPrefix(2) && text.RawPrefix(999) == raw);
    RECT rc{0, 0, 320, 160};
    text.CalculateRange(&rc);
    Bitmap bitmap(320, 160, PixelFormat32bppARGB);
    Graphics canvas(&bitmap);
    NeoStr::RenderOptions options;
    options.UpdateRenderCallback(nullptr, [&] { return &canvas; });
    int tags = 0;
    options.UpdateTagCallback([&](const auto& name, const auto& args) {
        Check(name == L"\U0001f680" && args.size() == 1 && args[0] == L"\U00020000");
        ++tags;
    });
    options.tagCallbackIndex = raw.find(L"[Tag") - 1;
    text.RenderPerChar(&rc, options);
    Check(tags == 1 && options.textLen == 4);
    Check(text.GetCharPos(1).x == text.GetCharPos(2).x && text.GetCharPos(1).x >= 0);
    Check(text.GetCharPos(3).x == text.GetCharPos(4).x && text.GetCharPos(3).x >= 0);
    Check(text.GetCharPos(5).x >= 0 && text.GetCharPos(6).x == -1);
    options.UpdateTagCallbackIndex(&text);
    text.RenderPerChar(&rc, options);
    Check(tags == 1);

    text.GetFormat(L"[Trigger=\U0001f680,\U00020000]\U0001f600[/Trigger]!");
    text.CalculateRange(&rc);
    text.RenderPerChar(&rc, options);
    const auto pos = text.GetCharPos(0);
    Check(text.OverlapTrigger(pos.x + 1, pos.y + 1, L"\U0001f680") == 0);
    Check(utf32_to_wide(text.GetCurrentTrigger(0).content) == L"\U00020000");

    bool called = false;
    text.LinkObject(reinterpret_cast<LPRO>(&text), [&](auto& params, auto&) -> DWORD {
        Check(params.size() == 2 && params[0] == L"\U0001f680" && params[1] == L"\U00020000");
        called = true;
        return FORMAT_INVALID_ICON;
    });
    text.GetFormat(L"[ICon=\U00020000,\U0001f680]Z");
    Check(called && text.SourceOffset(1) == std::wstring_view(text.GetRawText()).find(L'Z'));

    // Two code points with the same low 16 bits must use different cache entries.
    NeoStrFontCacheGDIPlus plus(NeoStrFontCacheGDIPlus::Measurement::GDIPlus);
    plus.Alloc();
    for (auto* cache : {&data.fontCache, &plus}) {
        const auto font = TestFont();
        cache->GetCharSizeWithCache(U'\U0001f600', font);
        cache->GetCharSizeWithCache(U'\uf600', font);
        const auto& entries = cache->GetCharSizeCacheItem(font).cache;
        Check(entries.contains(U'\U0001f600') && entries.contains(U'\uf600'));
    }
    plus.Release();
}

#ifdef NEOSTR_HARFBUZZ_GPU
#include "NeoStrD3D11Regression.h"
#endif

int wmain(int argc, wchar_t** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    cSurface::InitializeSurfaces();
    NeoStrContextGDIPlus context;
    Check(context.Initialize());
    CheckBitmapTransfer();
    CheckScrollCoordinates();
    context.Shutdown();
    CheckSubmission();
#ifdef NEOSTR_HARFBUZZ_GPU
    CheckGPU();
#endif
    cSurface::FreeSurfaces();
    GlobalData data;
    Check(argc == 3);
    const auto module = LoadLibraryW(argv[1]);
    Check(module);
    CheckLogicalSizes(module, data);
    CheckFormatAction(module, data);
    CheckFontAction(module, argv[2]);
    FreeLibrary(module);
    CheckUnicode(data);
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
        Check(text.SourceOffset(2) == 5);
        text.GetFormat(L"[B]ABC[/B]");
        Check(std::wstring_view(text.GetRawText()) == L"[B]ABC[/B]");
    }
    return 0;
}
