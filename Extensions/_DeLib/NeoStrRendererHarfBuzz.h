#pragma once

#include "NeoStrRendererGDIPlus.h"
#include "NeoStrD3D11Frame.h"

// Keep the existing metrics. Only replace drawing for eligible runtime targets.
class NeoStrRendererHarfBuzz final : public NeoStrRendererGDIPlus {
    NeoStrFrameSink<NeoStrD3D11Frame>& output;
    NeoStrD3D11Frame frame;
    bool enabled = false;
    bool recording = false;
    bool failed = false;

    bool Replay();
public:
    NeoStrRendererHarfBuzz(NeoStrFrameSink<Bitmap>& fallback,
        NeoStrFrameSink<NeoStrD3D11Frame>& output, const LOGFONT& base,
        NeoStrContextGDIPlus* context, NeoStrFontCacheGDIPlus* cache)
        : NeoStrRendererGDIPlus(fallback, base, context, cache), output(output) {}

    void EnableGPU(bool value) {
        if (enabled && !value) ReleaseGeometry();
        enabled = value;
    }
    void ReleaseGeometry() { frame.ReleaseGeometry(); }
    bool Begin(int width, int height) override;
    void SelectFont(const NeoStrFontStyle& style) override;
    void Draw(char32_t ch, float x, float y, std::uint32_t argb, const CharSize* debugBounds) override;
    bool Submit() override;
};
