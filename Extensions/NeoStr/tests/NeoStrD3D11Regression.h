#pragma once
#include <d3d11.h>
#include <wrl/client.h>

// Exercise real Fusion surfaces. Only this test copies the screen back to the CPU.
static int CheckScreen(ID3D11Device* device, ID3D11DeviceContext* context,
    ID3D11RenderTargetView* view, int alpha = 0, int background = 0) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    ComPtr<ID3D11Texture2D> source, copy;
    Check(SUCCEEDED(resource.As(&source)));
    D3D11_TEXTURE2D_DESC desc{};
    source->GetDesc(&desc);
    Check(desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM);
    desc.BindFlags = desc.MiscFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &copy)));
    context->CopyResource(copy.Get(), source.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    Check(SUCCEEDED(context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &map)));
    int red = 0, gray = 0, contrast = 0, edges = 0;
    const int expected = (alpha * 238 + 127) / 255;
    for (UINT y = 0; y < desc.Height; ++y) {
        for (UINT x = 0; x < desc.Width; ++x) {
            const auto* p = static_cast<BYTE*>(map.pData) + y * map.RowPitch + 4 * x;
            if (alpha) {
                Check(p[0] == p[1] && p[1] == p[2]);
                const auto diff = std::abs(int(p[0]) - background);
                contrast = (std::max)(contrast, diff);
                edges += diff > 0 && diff < expected;
                continue;
            }
            red += p[2] > 32 && p[0] < 8 && p[1] < 8;
            gray += p[0] > 20 && p[1] > 20 && p[2] > 20;
        }
    }
    context->Unmap(copy.Get(), 0);
    if (alpha) {
        Check(edges > 0 && std::abs(contrast - expected) <= 1);
        return contrast;
    }
    Check(red > 32);
    Check(gray > 32);
    return red;
}

// A rejected frame has no Submit. A subsequent external draw also skips Begin.
static void CheckRejectedFrame(GlobalData& data) {
    NeoStrAdapterFusion sink;
    NeoStrRendererHarfBuzz renderer(sink, sink, TestFont(), &data.ctx, &data.fontCache);
    renderer.EnableGPU(true);
    Check(!renderer.Begin(0, 64));
    Bitmap bitmap(64, 64, PixelFormat32bppARGB);
    {
        Graphics canvas(&bitmap);
        canvas.Clear(Color(0, 0, 0, 0));
        renderer.SetExternalTarget(&canvas);
        renderer.SelectFont(renderer.InitialStyle());
        renderer.Draw(U'A', 2, 2, 0xffffffff, nullptr);
        renderer.SetExternalTarget(nullptr);
    }
    int pixels = 0;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            Color pixel;
            Check(bitmap.GetPixel(x, y, &pixel) == Gdiplus::Ok);
            pixels += pixel.GetAlpha() != 0;
        }
    }
    Check(pixels > 0);
}

static void CheckGPU() {
    HWND window = CreateWindowExW(0, L"STATIC", L"NeoStr offscreen", WS_POPUP,
        0, 0, 320, 128, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
    Check(window);
    {
        LPSURFACE proto = nullptr;
        Check(GetSurfacePrototype(&proto, 32, ST_HWA_SCREEN, SD_D3D11) && proto);
        cSurface screen;
        screen.Create(320, 128, proto);
        screen.AttachWindow(window);
        screen.SetCurrentDevice();
        screen.SetPremultipliedAlpha(TRUE, TRUE);
        screen.SetClipRect(0, 0, 320, 128);
        const auto info = GetD3D11SurfaceInfo(&screen);
        auto* device = static_cast<ID3D11Device*>(info.m_pD3D11Device);
        auto* context = static_cast<ID3D11DeviceContext*>(info.m_pD3D11Context);
        Check(device && context);
        GlobalData data;
        CheckRejectedFrame(data);
        auto font = TestFont();
        font.lfHeight = -40;
        NeoStr text(font, RGB(255, 0, 0), 0, &data.ctx, &data.fontCache, &data.iconData);
        text.SetHWA(screen.GetDriver(), true, &screen);
        text.SetIConScale();
        RECT rect{0, 0, 300, 100};
        auto draw = [&](const wchar_t* raw, bool gpu, bool scroll = false, double ratio = 1.0) {
            data.iconData.ReleaseIConLib();
            text.GetFormat(raw, FORMAT_IGNORE_DEFAULTFLAG, true);
            const auto bounds = text.CalculateRange(&rect);
            Check(bounds.maxWidth > 0);
            NeoStr::RenderOptions options;
            int tags = 0;
            options.tagCallbackIndex = 0;
            options.UpdateTagCallback([&](const auto&, const auto&) { ++tags; });
            options.visibleRatio = ratio;
            if (!scroll) screen.BeginRendering(TRUE, 0);
            text.RenderPerChar(&rect, options);
            Check(tags == (wcsstr(raw, L"[Tag") ? 1 : 0));
            // Coordinate expressions can request an update outside the screen pass.
            NeoStr::BlitOptions query;
            query.bNoBlit = true;
            query.bScroll = scroll;
            query.scrollCoefX = scroll ? 0.05f : 0;
            text.BlitResult(nullptr, &rect, query);
            if (scroll) {
                Check(query.scrollOffsetX == 15);
                screen.BeginRendering(TRUE, 0);
            }
            const auto& icons = data.iconData.resizeCache;
            Check(icons.size() == 1 && std::get<3>(icons.begin()->first) == gpu);
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> view;
            context->OMGetRenderTargets(1, &view, nullptr);
            Check(view);
            NeoStr::BlitOptions blit;
            blit.bScroll = scroll;
            blit.scrollCoefX = scroll ? -0.02f : 0;
            text.BlitResult(&screen, &rect, blit);
            screen.EndRendering();
            return CheckScreen(device, context, view.Get());
        };
        const auto first = draw(L"AB[ICon=1]C", true);
        draw(L"[F=Noto Sans SC]\u6587\u5b57[ICon=1]", true, true);
        draw(L"[F=Noto Sans JP]\u304b\u306a[ICon=1]", true, false);
        draw(L"[Remark=2,Hi]AB[ICon=1]C", true);
        draw(L"[U]AB[!U][ICon=1][Tag=once]C", false);
        screen.SetPremultipliedAlpha(FALSE, FALSE);
        text.SetHWA(screen.GetDriver(), false, &screen);
        draw(L"AB[ICon=1]C", false);
        screen.SetPremultipliedAlpha(TRUE, TRUE);
        text.SetHWA(screen.GetDriver(), true, &screen);
        Check(draw(L"AB[ICon=1]C", true) == first);
        const auto partial = draw(L"[ICon=1]AAAAA", true, false, 0.5);
        Check(draw(L"[ICon=1]AAAAA", true, false, 0.75) > partial);
        Check(draw(L"[ICon=1]AAAAA", true) > partial);
        // Check both premultiplied paths against opaque backgrounds. A
        // straight-alpha screen would multiply edge coverage a second time.
        for (bool gpu : {false, true}) {
            text.SetHWA(screen.GetDriver(), true, gpu ? &screen : nullptr);
            for (int bg : {17, 238}) for (int alpha : {64, 128}) {
                text.SetColor((DWORD(alpha) << 24) | (bg == 17 ? 0xffffff : 0), true);
                text.GetFormat(L"WAa", FORMAT_IGNORE_DEFAULTFLAG, true);
                text.CalculateRange(&rect);
                NeoStr::RenderOptions options;
                screen.BeginRendering(TRUE, 0xff000000u | (bg * 0x10101));
                text.RenderPerChar(&rect, options);
                Microsoft::WRL::ComPtr<ID3D11RenderTargetView> view;
                context->OMGetRenderTargets(1, &view, nullptr);
                Check(view);
                NeoStr::BlitOptions blit;
                text.BlitResult(&screen, &rect, blit);
                screen.EndRendering();
                CheckScreen(device, context, view.Get(), alpha, bg);
            }
        }
        fprintf(stderr, "Fusion D3D11 text, icons, crop, reveal and fallback passed\n");
    }
    DestroyWindow(window);
}
