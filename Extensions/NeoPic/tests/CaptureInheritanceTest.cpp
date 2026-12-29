#include "CaptureAdapterMocks.h"
#include "../FrameCaptureBenchmark.h"
#include <cassert>
#include <iostream>
#include <stdexcept>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

class SecondaryProbe : public SecondaryFrameCapture {
public:
    using SecondaryFrameCapture::SecondaryFrameCapture;
    using SecondaryFrameCapture::ReadSource;
};

static void CheckSecondary(LPRDATA rd) {
    using Microsoft::WRL::ComPtr;
    SecondaryProbe probe(rd);
    ComPtr<ID3D11Texture2D> texture;
    D3D11_BOX region{};
    auto read = [&] { return probe.ReadSource(rd, texture, region); };
    auto rh = rd->rHo.hoAdRunHeader;
    assert(read() == E_PENDING);
    rd->surfaceReady = false;
    assert(probe.CaptureAndLoad(rd) == E_PENDING && mockHandoffs == 0);
    rd->surfaceReady = true;
    MockFrame frame;
    rh->rhFrame = &frame;
    assert(read() == E_PENDING);
    assert(probe.CaptureAndLoad(rd) == E_PENDING && mockHandoffs == 0);
    cSurface invalid(0, 0);
    frame.m_pSecondarySurface = &invalid;
    assert(read() == E_PENDING);
    cSurface source(16, 9);
    frame.m_pSecondarySurface = &source;
    source.driver = SD_D3D9;
    assert(read() == E_NOTIMPL);
    source.driver = SD_D3D11;
    source.type = 0;
    assert(read() == E_NOTIMPL);
    source.type = ST_HWA_RTTEXTURE;

    // The texture remains readable even without a window or final composition.
    MockEffect effect{1};
    frame.m_pEffect = &effect;
    frame.m_pEffectEx = &effect;
    frame.m_angle = 45;
    frame.m_xScale = 0.5f;
    frame.m_yScale = 2;
    frame.m_destPoint = {8, 16};
    frame.m_hotSpot = {4, 3};
    source.origin = {7, -2};
    assert(read() == E_POINTER);
    ComPtr<ID3D11Device> device;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    assert(SUCCEEDED(hr));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 32;
    desc.Height = 16;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target;
    hr = device->CreateTexture2D(&desc, nullptr, &target);
    assert(SUCCEEDED(hr));
    mockSecondaryTexture = target.Get();
    assert(read() == S_OK && texture.Get() == target.Get());
    assert(region.left == 0 && region.top == 0 && region.right == 16 && region.bottom == 9);
    mockSecondaryTexture = nullptr;
    rh->rhFrame = nullptr;
    std::cout << "PASS: secondary source validity and transformed frame with padded WARP texture\n";
}

inline int scriptedDestructions = 0;
class ScriptedCapture : public FrameCapture {
protected:
    HRESULT CaptureSurface(LPRDATA rdPtr, std::unique_ptr<cSurface>& surface) override {
        ++calls;
        if (calls == throwAt) throw std::runtime_error("injected capture failure");
        if (failAll || calls == failAt) return E_PENDING;
        const auto size = OutputSize(rdPtr, {320, 240});
        surface = std::make_unique<cSurface>(size.cx, size.cy);
        surface->generation = calls;
        return S_OK;
    }
public:
    int calls = 0, failAt = 0, throwAt = 0;
    bool failAll = false;
    explicit ScriptedCapture(LPRDATA) : FrameCapture(CaptureBackend::Secondary) {}
    ~ScriptedCapture() override { ++scriptedDestructions; }
};

struct DcProbe : DcFrameCapture {
    using DcFrameCapture::InitializeBitmap;
};

int main() {
    {
        cSurface bitmap(3, 2);
        bitmap.failAlphaLock = true;
        assert(!DcProbe::InitializeBitmap(&bitmap));
        bitmap.failAlphaLock = false;
        assert(DcProbe::InitializeBitmap(&bitmap));
        for (auto a : bitmap.alpha) assert(a == 255);
    }
    MockRunHeader rh;
    MockHeader2 header;
    MockApp app;
    app.m_pHdr2 = &header;
    rh.rhApp = &app;
    MockRunData rd;
    rd.rHo.hoAdRunHeader = &rh;
    CheckSecondary(&rd);
    for (const auto backend : {CaptureBackend::Dc, CaptureBackend::Secondary}) {
        auto capture = CreateFrameCapture(&rd, backend);
        assert(capture->Backend() == backend);
        auto measured = CreateFrameCaptureBenchmark(&rd, backend, {2, 1});
        assert(measured->Backend() == backend);
    }
    const auto retired = static_cast<CaptureBackend>(2);
    assert(CreateFrameCapture(&rd, retired)->Backend() == CaptureBackend::Dc);
    assert(CreateFrameCaptureBenchmark(&rd, retired)->Backend() == CaptureBackend::Dc);
    rd.display.driver = SD_D3D9;
    for (const auto backend : {CaptureBackend::Dc, CaptureBackend::Secondary}) {
        auto capture = CreateFrameCapture(&rd, backend);
        auto measured = CreateFrameCaptureBenchmark(&rd, backend, {2, 1});
        assert(capture->Backend() == CaptureBackend::Dc && dynamic_cast<DcFrameCapture*>(capture.get()));
        assert(measured->Backend() == CaptureBackend::Dc
            && dynamic_cast<FrameCaptureBenchmark<DcFrameCapture>*>(measured.get()));
    }
    rd.surfaceReady = false;
    {
        cSurface prototype;
        prototype.driver = SD_D3D9;
        app.m_protoLogScreen = &prototype;
        assert(CreateFrameCapture(&rd, CaptureBackend::Secondary)->Backend() == CaptureBackend::Dc);
        assert(CreateFrameCaptureBenchmark(&rd, CaptureBackend::Secondary)->Backend() == CaptureBackend::Dc);
        app.m_protoLogScreen = nullptr;
        // Unknown readiness is not proof of DX9; do not guess a different mode.
        assert(CreateFrameCapture(&rd, CaptureBackend::Secondary)->Backend() == CaptureBackend::Secondary);
    }
    rd.surfaceReady = true;
    rd.display.driver = 0; // Other renderer modes retain the existing failure policy.
    assert(CreateFrameCapture(&rd, CaptureBackend::Secondary)->Backend() == CaptureBackend::Secondary);
    rd.display.driver = SD_D3D11;
    assert(CreateFrameCapture(&rd, CaptureBackend::Secondary)->Backend() == CaptureBackend::Secondary);
    std::cout << "PASS: DX9 normal/benchmark fallback to DC, prototype readiness and DX11 selection\n";
    {
        auto capture = std::make_unique<ScriptedCapture>(&rd);
        FrameCapture* base = capture.get();
        assert(base->CaptureAndLoad(&rd) == S_OK);
        assert(capture->calls == 1 && mockHandoffs == 1);
    }
    mockPublished.reset();
    mockHandoffs = 0;
    {
        auto capture = std::make_unique<FrameCaptureBenchmark<ScriptedCapture>>(&rd, CaptureBenchmarkOptions{4, 2});
        capture->failAt = 3;
        std::unique_ptr<FrameCapture> base = std::move(capture);
        SIZE output{};
        assert(base->CaptureAndLoad(&rd, &output) == S_OK);
        const auto derived = static_cast<FrameCaptureBenchmark<ScriptedCapture>*>(base.get());
        assert(derived->calls == 6 && mockHandoffs == 5);
        assert(mockOwnedHandoff && mockPublished->generation == 6 && mockSurfaceCount == 1);
        assert(output.cx == 640 && output.cy == 480);
        derived->failAll = true;
        const int published = mockHandoffs;
        assert(FAILED(base->CaptureAndLoad(&rd)));
        assert(derived->calls == 8 && mockHandoffs == published);
        assert(mockPublished->generation == 6); // Failed warmup preserves the old snapshot.
    }
    {
        FrameCaptureBenchmark<ScriptedCapture> capture(&rd, {2, 2});
        capture.throwAt = 2;
        bool caught = false;
        try { capture.CaptureAndLoad(&rd); } catch (const std::runtime_error&) { caught = true; }
        assert(caught && capture.calls == 2);
        capture.throwAt = 0;
        assert(capture.CaptureAndLoad(&rd) == S_OK);
        assert(capture.calls == 6); // Session state recovered.
    }
    assert(scriptedDestructions == 3);
    mockPublished.reset();
    assert(mockSurfaceCount == 0);
    std::cout << "PASS: backend factory, virtual single/benchmark dispatch, owned handoff, failure and exception cleanup\n";
}
