#ifdef NEOSTR_HARFBUZZ_GPU
#include "NeoStrRendererHarfBuzz.h"
#include "NeoStrDefinitions.h"
#include "NeoStrHarfBuzzBatch.h"
#include <hb-directwrite.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

bool NeoStrRendererHarfBuzz::Begin(int width, int height) {
    failed = false;
    // A rejected Begin has no matching Submit to leave recording mode.
    recording = enabled && width > 0 && height > 0
        && Cache()->measurement == NeoStrFontCacheGDIPlus::Measurement::GDI;
#ifdef _BLUR
    recording = false;
#endif
    if (!recording) return NeoStrRendererGDIPlus::Begin(width, height);
    frame.width = (std::min)(width, int(D3D11_TEXTURE_SIZE));
    frame.height = (std::min)(height, int(D3D11_TEXTURE_SIZE));
    frame.batch->Begin();
    return true;
}

void NeoStrRendererHarfBuzz::SelectFont(const NeoStrFontStyle& style) {
    if (recording) frame.batch->SelectFont(style);
    else NeoStrRendererGDIPlus::SelectFont(style);
}

void NeoStrRendererHarfBuzz::Draw(char32_t ch, float x, float y, std::uint32_t argb,
    const CharSize* debugBounds) {
    if (recording && !debugBounds) {
        frame.batch->Draw(ch, x, y, argb);
        return;
    }
    if (failed) return;
    if (recording && !Replay()) {
        failed = true;
        return;
    }
    NeoStrRendererGDIPlus::Draw(ch, x, y, argb, debugBounds);
}

// Replay just the draw list. Running the core again would duplicate tag
// callbacks, animation updates and nested remarks.
bool NeoStrRendererHarfBuzz::Replay() {
    recording = false;
    if (!NeoStrRendererGDIPlus::Begin(frame.width, frame.height)) return false;
    const auto& batch = *frame.batch;
    size_t last = size_t(-1);
    for (const auto& p : batch.placements) {
        if (p.style >= batch.styles.size()) return false;
        if (p.style != last) {
            last = p.style;
            NeoStrRendererGDIPlus::SelectFont(batch.styles[last]);
        }
        NeoStrRendererGDIPlus::Draw(p.point, p.x, p.y, p.argb, nullptr);
    }
    if (!batch.styles.empty() && last != batch.styles.size() - 1)
        NeoStrRendererGDIPlus::SelectFont(batch.styles.back());
    frame.ReleaseGeometry();
    return true;
}

bool NeoStrRendererHarfBuzz::Submit() {
    if (failed) {
        failed = false;
        return false;
    }
    if (!recording) return NeoStrRendererGDIPlus::Submit();
    ComPtr<IDWriteFactory> factory;
    ComPtr<IDWriteGdiInterop> interop;
    auto open = [&](const NeoStrFontStyle& style, float& baseline) -> hb_face_t* {
        const auto native = NativeFont(style);
        if (Cache()->HasFont(NeoStrFontInfoGDIPlus(native))) return nullptr;
        const auto& entry = Cache()->GetCharSizeCacheItem(native);
        if (!entry.hdc || !entry.hFont || !entry.hOldObj) return nullptr;
        if (!interop && (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(factory.GetAddressOf()))) ||
            FAILED(factory->GetGdiInterop(&interop)))) return nullptr;
        // Borrow the same selected face (including the TTC index) as GDI.
        // DirectWrite lends its tables rather than copying the entire CJK font.
        ComPtr<IDWriteFontFace> face;
        if (FAILED(interop->CreateFontFaceFromHdc(entry.hdc, &face))
            || face->GetSimulations() != DWRITE_FONT_SIMULATIONS_NONE) return nullptr;
        DWRITE_FONT_METRICS metrics{};
        face->GetMetrics(&metrics);
        if (!metrics.designUnitsPerEm) return nullptr;
        baseline = std::abs(float(style.height)) * metrics.ascent / metrics.designUnitsPerEm;
        return hb_directwrite_face_create(face.Get());
    };
    if (frame.batch->Build(open) && output.Submit(frame)) {
        recording = false;
        return true;
    }
    return Replay() && NeoStrRendererGDIPlus::Submit();
}
#endif
