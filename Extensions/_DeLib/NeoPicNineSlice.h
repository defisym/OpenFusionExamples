#pragma once

#include "NineSlice.h"
#include "NeoPicRenderer.h"

// Hold library slots across frames, but read their current handles on every
// render. A reload can replace the underlying image without changing its path.
class NeoPicNineSlice {
    NineSlice slice;
    std::array<SurfaceLibValue*, NineSlice_MaxFrame> entries{};
    bool reload = true;
    std::size_t generation = 0;

public:
    explicit NeoPicNineSlice(const JsonData& data) : slice(data) {}
    NeoPicNineSlice(const NeoPicNineSlice&) = delete;
    NeoPicNineSlice& operator=(const NeoPicNineSlice&) = delete;
    ~NeoPicNineSlice() { ResetReference(); }

    void ResetReference() {
        for (auto& entry : entries) {
            if (entry) entry->UnrefImage();
            entry = nullptr;
        }
        reload = true;
        ++generation;
    }

    template<class Lookup>
    NeoPicRenderer::SliceResult Render(NeoPicRenderer& renderer, NeoPicTexture::Size requested,
                                       const NeoPicRenderer::Transform& transform, Lookup&& lookup) {
        const bool changed = reload;
        if (reload) {
            ResetReference();
            const auto source = generation;
            const auto& files = slice.GetNineSliceFrameData()->files;
            for (std::size_t i = 0; i < entries.size(); ++i) {
                auto* entry = files[i].empty() ? nullptr : lookup(files[i]);
                // A load callback may change the source or recursively render.
                if (generation != source) return {};
                entries[i] = entry;
                if (!entries[i]) {
                    ResetReference();
                    return {};
                }
                entries[i]->RefImage();
            }
            reload = false;
        }

        NeoPicRenderer::Tiles tiles;
        for (std::size_t i = 0; i < tiles.size(); ++i) tiles[i] = entries[i]->Base();
        return renderer.RenderNineSlice(tiles, requested, slice.GetNineSliceSettings()->stretch,
                                        changed, transform);
    }
};
