// Win32 SDK regression using real software surfaces. No window or D3D device.
#include "../Common.h"
#include "../NeoPicRendererFusion.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

static void Check(bool ok) {
    if (!ok) throw std::runtime_error("NeoPic Fusion surface regression");
}

static void CheckLibraryBindings() {
    GlobalData app;
    EDITDATA settings{};
    settings.memoryLimit = 1536;
    settings.sizeLimit = 10;
    RUNDATA display{}, first{}, peer{}, world{};
    display.pData = &app;
    BindNeoPicLibrary(&display, settings);
    Check(!display.pLib);

    objInfoList uiInfo{}, peerInfo{}, worldInfo{};
    auto bind = [&](RUNDATA& object, objInfoList& info, const wchar_t* name) {
        object.isLib = true;
        object.pData = &app;
        object.rHo.hoIdentifier = IDENTIFIER;
        object.rHo.hoOiList = &info;
        wcscpy_s(info.oilName, name);
        BindNeoPicLibrary(&object, settings);
    };
    bind(first, uiInfo, L"UI");
    settings.autoClean = true;
    settings.memoryLimit = 2048;
    bind(peer, peerInfo, L"UI");
    bind(world, worldInfo, L"World");
    Check(first.pLib == peer.pLib && world.pLib != first.pLib);
    Check(!peer.pLib->autoClean && peer.pLib->memoryLimit == 1536);
    Check(world.pLib->autoClean && world.pLib->memoryLimit == 2048);
    Check(&first.pLib->preload == &peer.pLib->preload && &first.pLib->preload != &world.pLib->preload);

    NeoPicLibrarySource source;
    source.Set(&first);
    NeoPicPicture picture;
    std::unique_ptr<cSurface> input(CreateSurface(32, 4, 2));
    LoadFromPointer(&first, L"hero", input.get(), LoadFromPointerFlags_NoFullPath);
    Check(!world.pLib->entries.contains(L"hero"));
    picture.Attach(peer.pLib->entries.at(L"hero"));
    Check(first.pLib->Owns(picture.Entry()) && !world.pLib->Owns(picture.Entry()));
    auto* originalLibrary = first.pLib;
    UnbindNeoPicLibrary(&first);
    Check(source.Object() == &peer && peer.pLib->preload.rdPtr == &peer);
    UnbindNeoPicLibrary(&peer);
    Check(!source.Object() && !originalLibrary->preload.rdPtr);

    // Reusing a runtime address for another name cannot retarget the source.
    bind(first, uiInfo, L"World");
    Check(!source.Object() && first.pLib == world.pLib);
    bind(peer, peerInfo, L"UI");
    Check(source.Object() == &peer && peer.pLib == originalLibrary);
    Check(picture.Entry() == &peer.pLib->entries.at(L"hero"));
    UnbindNeoPicLibrary(&first);
    UnbindNeoPicLibrary(&world);
    UnbindNeoPicLibrary(&peer);

    // The SDK provides a fixed-size name buffer. Do not read adjacent fields.
    std::fill(std::begin(uiInfo.oilName), std::end(uiInfo.oilName), L'X');
    Check(NeoPicLibraryName(&first) == std::wstring(std::size(uiInfo.oilName), L'X'));
    first.rHo.hoOiList = nullptr;
    Check(NeoPicLibraryName(&first).empty());
    std::puts("PASS NeoPic Fusion object names, display-first creation, same-name handoff and cross-frame cache");
}

static void CheckBitmapDepth() {
    cSurface input;
    CreateSurface(&input, 24, 7, 3);
    input.SetPixel(0, 0, RGB(21, 99, 232));
    _AddAlpha(&input, 123);
    cSurface scaled;
    CreateSurface(&scaled, 32, 4, 4);
    scaled.Clone(input, 3, 2);
    Check(scaled.GetDepth() == 24 && scaled.HasAlpha());
#ifdef OFE_BITMAP_RASTER
    {
        auto lock = GetSfCoef(&scaled);
        Check(lock.pData && !FusionPixelView(std::move(lock)).Valid());
        Check(!lock.Surface() && !lock.pData && !lock.pAlphaData);
    }
#endif

    auto handle = NeoPicImageIOFusion::Clone(nullptr, &input);
    auto copy = NeoPicTextureFusion::Native(handle);
    Check(copy && copy->GetDepth() == 32 && input.GetDepth() == 24);
    COLORREF pixel{};
    Check(copy->GetPixel(0, 0, pixel) && pixel == RGB(21, 99, 232));
    {
        auto lock = GetSfCoef(copy);
        Check(lock.byte == 4 && lock.pAlphaData && lock.pAlphaData[0] == 123);
#ifdef OFE_BITMAP_RASTER
        static_assert(!std::is_copy_constructible_v<FusionPixelView>);
        static_assert(!std::is_constructible_v<ofe::graphics::PixelView,FusionPixelView&&>);
        FusionPixelView first(std::move(lock));
        FusionPixelView moved(std::move(first));
        FusionPixelView view(nullptr);
        view = std::move(moved);
        Check(!first.Valid() && !moved.Valid() && !lock.Surface());
        Check(view.Valid() && view.Mode() == ofe::graphics::AlphaMode::Separate);
        Check(view.AlphaRow(0)[0] == 123 && view.AlphaRow(2)[0] == 123);
#endif
    }
    Check(StackBlur(copy, 1, 2.0f, 1));
    cSurface opaque;
    CreateSurface(&opaque, 32, 7, 3);
    opaque.SetPixel(0,0,RGB(21,99,232));
    ofe::graphics::Projection projection;
    Check(ofe::graphics::PrepareProjection({7,3}, L"{{2,0,0},{0,1,0},{0,0,1}}", 2,1,projection));
    Check(projection.hotX == 4 && projection.hotY == 1);
    for (auto matrix : {L"1 0 0 0 0 0 0 0 1", L"1 0 0 0 1 0 -1 0 1", L"1e100 0 0 0 1 0 0 0 1",
                        L"1 0 0 0 1 0 1 0 1", L"1 0 0 0 1 0 0 nan 1", L"2 0 0 0 1 0 0 0 1 extra"}) {
        ofe::graphics::Projection invalid;
        Check(!ofe::graphics::PrepareProjection({7,3}, matrix, -1,0,invalid));
    }
    {
        auto lock = GetSfCoef(copy);
        ReleaseSfCoef(copy,lock);
        Check(!lock.pData && !lock.pAlphaData && !lock.Surface());
    }
    auto projected = PerspectiveTransformation(&opaque,projection);
    Check(projected && projected->GetWidth()==14 && IsOpaque(projected.get()));
    Check(projected->GetPixel(0,0,pixel) && pixel == RGB(21,99,232));
    Check(_AddAlpha(&opaque));
    {
        auto coef = GetSfAlphaCoef(&opaque);
        if (coef.alphaPitch > 7) coef.pAlphaData[7] = 0;
    }
    Check(IsOpaque(&opaque));
    {
        auto coef = GetSfAlphaCoef(&opaque);
        coef.pAlphaData[0] = 0;
    }
    Check(!IsOpaque(&opaque));
    Check(copy->GetWidth() == 7 && copy->GetHeight() == 3 && copy->GetDepth() == 32);
    auto lock = GetSfCoef(copy);
    Check(lock.pAlphaData && lock.pAlphaData[0] == 123);
}

static void CheckPixels() {
    GlobalData data;
    auto& library = data.libraries.GetOrCreate(L"Images", data.processHandle.hProcess, false, 2048, 0);
    RUNDATA object{};
    object.pData = &data;
    NeoPicRendererFusion renderer(&object);
    object.pRenderer = &renderer;
    std::unique_ptr<cSurface> tile(CreateSurface(32, 2, 2));
    Check(tile && tile->IsValid());
    tile->CreateAlpha();
    const COLORREF colors[] = {RGB(11, 21, 31), RGB(44, 55, 66),
                               RGB(77, 88, 99), RGB(120, 130, 140)};
    const BYTE opacity[] = {0, 72, 160, 255};
    for (int i = 0; i < 4; ++i) tile->SetPixel(i % 2, i / 2, colors[i]);
    auto alpha = tile->LockAlpha();
    Check(alpha != nullptr);
    for (int i = 0; i < 4; ++i) alpha[(i / 2) * tile->GetAlphaPitch() + i % 2] = opacity[i];
    tile->UnlockAlpha();

    NeoPicPicture picture;
    object.pPicture = &picture;
    auto source = NeoPicTextureFusion::Adopt(std::move(tile));
    auto result = object.pRenderer->Mosaic(*source, {5, 3});
    auto image = NeoPicTextureFusion::Native(result);
    Check(image && image->IsValid() && image->HasAlpha());
    source.reset();
    picture.SetLocal(std::move(result));
    object.zoomScale = {-1.5f, 2.0f};
    Check(GetOriginalWidth(&object) == 5 && GetOriginalHeight(&object) == 3);
    Check(GetCurrentWidth(&object) == 7 && GetCurrentHeight(&object) == 6);
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 5; ++x) {
            COLORREF pixel{};
            Check(image->GetPixel(x, y, pixel));
            Check(pixel == colors[(y % 2) * 2 + x % 2]);
        }
    }
    alpha = image->LockAlpha();
    Check(alpha != nullptr);
    bool ok = true;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 5; ++x)
            ok &= alpha[y * image->GetAlphaPitch() + x] == opacity[(y % 2) * 2 + x % 2];
    image->UnlockAlpha();
    Check(ok);

    // Two displays of one library image may use different flip variants.
    // The repeated pattern alone would be symmetric across both axes.
    const COLORREF marker = RGB(213, 42, 55);
    image->SetPixel(0, 0, marker);
    picture.Publish(library, L"tile");
    NeoPicPicture second;
    second.Attach(*picture.Entry());
    const auto base = picture.Source();
    for (const bool dx11 : {false, true}) {
        data.bDX11 = dx11;
        library.UpdateLib(L"tile", L"test", base);
        for (const auto flip : {2, 3, 1, 0}) {
            const NeoPicRenderer::Transform pose{
                flip & 1 ? -1.f : 1.f, flip & 2 ? -1.f : 1.f, 0, 0, 0, false};
            Check(renderer.Select(picture, pose));
            Check(renderer.Select(second, pose));
            Check(picture.Source() == second.Source());
            auto surface = NeoPicTextureFusion::Native(picture.Source());
            for (int y = 0; y < 3; ++y) {
                for (int x = 0; x < 5; ++x) {
                    COLORREF pixel{};
                    const int sx = flip & 1 ? 4 - x : x;
                    const int sy = flip & 2 ? 2 - y : y;
                    Check(surface->GetPixel(x, y, pixel));
                    Check(pixel == (sx == 0 && sy == 0 ? marker : colors[(sy % 2) * 2 + sx % 2]));
                }
            }
        }
    }
    Check(library.entries.size() == 1 && picture.Entry()->refCount.curRef == 2);

    // Passing a native pointer into the legacy action must detach a clone,
    // without adopting or releasing the other display's library resource.
    std::wstring fileName, filePath, key;
    object.FileName = &fileName;
    object.FilePath = &filePath;
    object.Key = &key;
    object.hotSpotPos = HotSpotPos::LT;
    LoadFromPointer(&object, L"copy", image, LoadFromPointerFlags_NoFullPath);
    Check(!picture.Entry() && second.Entry()->refCount.curRef == 1);
    Check(NeoPicTextureFusion::Native(picture.Source()) != image);
    Check(NeoPicTextureFusion::Native(second.Source()) == image);
    auto replacement = NeoPicTextureFusion::Adopt(CreateSurface(32, 8, 6));
    library.UpdateLib(L"tile", L"replacement", replacement);
    Check(second.Source() == replacement && second.Changed());
    Check(GetOriginalWidth(&object) == 5 && GetOriginalHeight(&object) == 3);
    object.pPicture = &second;
    RefreshPicture(&object);
    Check(!second.Changed() && object.rHo.hoImgWidth == 8 && object.rHo.hoImgHeight == 6);
    second.SetLocal({});
    library.ResetLib();
    Check(library.entries.empty());
}

static void CheckImport(const char* directory, const char* path) {
    auto* filters = CImageFilterMgr::CreateInstance();
    Check(filters != nullptr);
    std::unique_ptr<CImageFilterMgr, void(*)(CImageFilterMgr*)> owner(filters,
        [](CImageFilterMgr* mgr) { mgr->Delete(); });
    filters->Initialize(directory, 0);
    mv app{};
    app.mvImgFilterMgr = filters;
    RunHeader rh{};
    rh.rh4.rh4Mv = &app;
    RUNDATA rd{};
    rd.rHo.hoAdRunHeader = &rh;

    std::ifstream file(path, std::ios::binary);
    std::vector<BYTE> bytes((std::istreambuf_iterator<char>(file)), {});
    Check(!bytes.empty());
    std::wstring name = std::filesystem::path(path).wstring();
    cSurface reference;
    CreateSurface(&reference, 32, 4, 4);
    Check(ImportImage(filters, name.c_str(), &reference, nullptr, 0));
    for (bool memory : {false, true}) for (bool original : {false, true}) {
        cSurface image;
        CreateSurface(&image, 24, 4, 4);
        bool ok = memory
            ? _LoadFromMemFile(&image, bytes.data(), DWORD(bytes.size()), &rd, 5, 3, original, false)
            : _LoadFromFile(&image, name.c_str(), &rd, 5, 3, original, false);
        Check(ok && image.GetDepth() == 32);
        Check(image.GetWidth() == (original ? reference.GetWidth() : 5));
        Check(image.GetHeight() == (original ? reference.GetHeight() : 3));
        Check(bool(image.HasAlpha()) == bool(reference.HasAlpha()));
        if (original && image.HasAlpha()) {
            auto expected = GetSfAlphaCoef(&reference);
            auto actual = GetSfAlphaCoef(&image);
            Check(expected.pAlphaData && actual.pAlphaData);
            for (int y = 0; y < image.GetHeight(); ++y)
                Check(!std::memcmp(expected.pAlphaData+y*expected.alphaPitch,
                                   actual.pAlphaData+y*actual.alphaPitch, image.GetWidth()));
        }
    }
    std::printf("PASS %s (default %d-bit, owned 32-bit, file and memory, native and scaled)\n",
                path, reference.GetDepth());
}

int main(int argc, char** argv) {
    cSurface::InitializeSurfaces();
    try {
        for (int i = 2; i < argc; ++i) CheckImport(argv[1], argv[i]);
        CheckLibraryBindings();
        CheckBitmapDepth();
        CheckPixels();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        cSurface::FreeSurfaces();
        return 1;
    }
    cSurface::FreeSurfaces();
    std::puts("PASS NeoPic Fusion software mosaic RGB, alpha, shared flips, native clone, reload and release");
}
