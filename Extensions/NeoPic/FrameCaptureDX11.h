#pragma once

#include "Common.h"
#include <d3d11.h>
#include <wrl/client.h>
#include "CaptureBlit.h"

class Dx11FrameCapture : public FrameCapture {
    CaptureBlit blit;
protected:
    using Texture = Microsoft::WRL::ComPtr<ID3D11Texture2D>;
    explicit Dx11FrameCapture(CaptureBackend backend) : FrameCapture(backend) {}
    virtual HRESULT ReadSource(LPRDATA rdPtr, Texture& texture, D3D11_BOX& region) = 0;

    HRESULT CaptureSurface(LPRDATA rdPtr, std::unique_ptr<cSurface>& output) override {
        const auto display = WinGetSurface(rdPtr);
        if (!display) return E_PENDING;
        if (display->GetDriver() != SD_D3D11) return E_NOTIMPL;
        Texture texture;
        D3D11_BOX region{};
        const HRESULT hr = ReadSource(rdPtr, texture, region);
        if (FAILED(hr)) return hr;
        return Normalize(rdPtr, texture.Get(), region, output);
    }

    HRESULT Normalize(LPRDATA rdPtr, ID3D11Texture2D* source, const D3D11_BOX& region,
        std::unique_ptr<cSurface>& output) {
        if (!source) return E_POINTER;
        auto rh = rdPtr->rHo.hoAdRunHeader;
        // Client pixels identify the capture AREA, not NeoPic's scene-unit size.
        const auto size = OutputSize(rdPtr, {static_cast<LONG>(region.right - region.left), static_cast<LONG>(region.bottom - region.top)});
        const int width = size.cx, height = size.cy;
        if (width <= 0 || height <= 0) return E_INVALIDARG;
        if (DiagnosticsEnabled())
        {
            D3D11_TEXTURE2D_DESC input{};
            source->GetDesc(&input);
            char details[320];
            sprintf_s(details, "NeoPic capture native-source=%ux%u format=%u valid=%u,%u..%u,%u output-logical=%dx%d\n",
                input.Width, input.Height, unsigned(input.Format), region.left, region.top, region.right, region.bottom, width, height);
            OutputDebugStringA(details);
        }
        auto candidate = std::unique_ptr<cSurface>(CreateHWASurface(rdPtr, 32, width, height, ST_HWA_RTTEXTURE));
        if (!candidate || !candidate->IsValid()) return E_FAIL;
        // Mark the image as alpha-capable without initializing a CPU alpha plane;
        // the shader writes alpha=1 for the whole logical image.
        candidate->CreateAlpha();
        HRESULT rendered = E_FAIL;
        {
            constexpr RGBAREF opaqueBlack = static_cast<RGBAREF>(0xFF000000u);
            RenderHelper rendering{candidate.get(), TRUE, opaqueBlack};
            const auto info = GetD3D11SurfaceInfo(candidate.get());
            if (info.m_nD3DVersion != 11 || !info.m_pD3D11Device || !info.m_pD3D11Context
                || !info.m_ppD3D11RenderTargetView) return E_NOINTERFACE;
            auto target = *static_cast<ID3D11RenderTargetView**>(info.m_ppD3D11RenderTargetView);
            if (!target) return E_POINTER;
            auto context = static_cast<ID3D11DeviceContext*>(info.m_pD3D11Context);
            if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) return E_INVALIDARG;
            const bool resample = rh->rhApp->m_pHdr2
                && (rh->rhApp->m_pHdr2->dwOptions & AH2OPT_RESAMPLESTRETCH);
            rendered = blit.Draw(context, source, region, target, static_cast<UINT>(width), static_cast<UINT>(height), resample);
        }
        if (FAILED(rendered)) return rendered;
        // Copy and draw are ordered on Fusion's immediate context. Subsequent
        // GPU consumers use the owned RTT directly. Bitmap reads synchronize
        // at readback, so publishing a snapshot needs no CPU fence.
        output = std::move(candidate);
        return S_OK;
    }

public:
    ~Dx11FrameCapture() override {
        const bool initialized = blit.IsInitialized();
        blit.Reset();
        if (initialized) Report(S_OK, "native capture cache released (published snapshots have separate ownership)");
    }
};

class SecondaryFrameCapture : public Dx11FrameCapture {
protected:
    // A Surface's logical dimensions describe the valid image independently
    // of its native allocation padding and the physical window dimensions.
    HRESULT ReadSource(LPRDATA rdPtr, Texture& native, D3D11_BOX& region) override {
        auto rh = rdPtr->rHo.hoAdRunHeader;
        auto frame = rh->rhFrame;
        if (!frame) return E_PENDING;
        auto source = frame->m_pSecondarySurface;
        if (DiagnosticsEnabled())
        {
            const auto app = rh->rhApp;
            char state[384];
            sprintf_s(state, "NeoPic secondary state appAlwaysSecondary=%d frameAlwaysSecondary=%d source=%p oldTransitionSurface=%p layerEffectData=%d appFrameMatches=%d\n",
                app ? int(app->m_bAlwaysUseSecondarySurface) : -1,
                int(frame->m_bAlwaysUseSecondarySurface), static_cast<void*>(source),
                static_cast<void*>(app ? app->m_pOldSecondarySurface : nullptr),
                frame->m_pLayerEffects != nullptr, app && app->m_Frame == frame);
            OutputDebugStringA(state);
        }
        if (!source || !source->IsValid()) {
            Report(E_PENDING, "secondary source unavailable");
            return E_PENDING;
        }
        if (source->GetDriver() != SD_D3D11 || source->GetType() != ST_HWA_RTTEXTURE) {
            Report(E_NOTIMPL, "secondary source is not a DX11 RTT");
            return E_NOTIMPL;
        }
        // Capture the stored image in texture coordinates, independently of
        // the window, drawing origin and any subsequent frame composition.
        const int sourceWidth = source->GetWidth(), sourceHeight = source->GetHeight();
        if (sourceWidth <= 0 || sourceHeight <= 0) return E_INVALIDARG;
        // Capture the resource while this source RTT is active, then keep its
        // native identity before activating the destination. Do not sample a
        // Surface through mutable/current-target bookkeeping during the draw.
        {
            RenderHelper reading{source, FALSE};
            const auto info = GetD3D11SurfaceInfo(source);
            if (info.m_nD3DVersion != 11 || !info.m_ppD3D11RenderTargetTexture) return E_NOINTERFACE;
            native = *static_cast<ID3D11Texture2D**>(info.m_ppD3D11RenderTargetTexture);
        }
        if (!native) return E_POINTER;
        region = {0, 0, 0, static_cast<UINT>(sourceWidth), static_cast<UINT>(sourceHeight), 1};
        return S_OK;
    }
public:
    explicit SecondaryFrameCapture(LPRDATA rdPtr) : Dx11FrameCapture(CaptureBackend::Secondary) { (void)rdPtr; }
};
