#pragma once

#include "NeoStrLayout.h"
#include <hb-gpu.h>
#include <hb-ot.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// One ordered draw list. The caller owns layout, including advances, fallback
// and the positions of remarks. No window system or graphics API is needed here.
class NeoStrHarfBuzzBatch {
public:
    struct Placement {
        char32_t point;
        float x, y;
        std::uint32_t argb;
        size_t style;
    };
    struct Vertex {
        float x, y, u, v, nx, ny, unitsPerPixel;
        std::uint32_t offset, argb;
    };

    std::vector<NeoStrFontStyle> styles;
    std::vector<Placement> placements;
    std::vector<Vertex> vertices;
    std::vector<char> outlines;
    bool changed = false;

    void Begin() {
        styles.clear();
        placements.clear();
        vertices.clear();
        changed = false;
    }

    void SelectFont(const NeoStrFontStyle& style) {
        if (styles.empty() || styles.back() != style) styles.push_back(style);
    }

    void Draw(char32_t point, float x, float y, std::uint32_t argb) {
        placements.push_back({point, x, y, argb, styles.size() - 1});
    }

    // Open returns a new face and the baseline offset in pixels. Reuse only
    // the current text's unchanged prefix during animation or gradual reveal.
    template<class Open>
    bool Build(Open open) {
        if (placements.size() < glyphs.size() || styles.size() < previous.size()
            || !std::equal(previous.begin(), previous.end(), styles.begin())) Reset();
        for (size_t i = 0; i < glyphs.size(); ++i) {
            if (glyphs[i].point != placements[i].point || glyphs[i].style != placements[i].style) {
                Reset();
                break;
            }
        }
        if (glyphs.size() < placements.size()) {
            changed = true;
            previous = styles;
            std::unique_ptr<hb_gpu_draw_t, decltype(&hb_gpu_draw_destroy)>
                encoder(hb_gpu_draw_create_or_fail(), hb_gpu_draw_destroy);
            if (!encoder) return false;
            std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font(nullptr, hb_font_destroy);
            size_t current = size_t(-1);
            float baseline = 0, scale = 0;
            for (size_t i = glyphs.size(); i < placements.size(); ++i) {
                const auto& p = placements[i];
                if (p.style >= styles.size()) return false;
                if (p.style != current) {
                    current = p.style;
                    const auto& style = styles[current];
                    if (!style.height || style.underline || style.strikeOut) return false;
                    auto* face = open(style, baseline);
                    if (!face) return false;
                    const auto em = hb_face_get_upem(face);
                    font.reset(hb_font_create(face));
                    hb_face_destroy(face);
                    if (!em || !font || font.get() == hb_font_get_empty()) return false;
                    hb_ot_font_set_funcs(font.get());
                    hb_font_set_scale(font.get(), em, em);
                    const hb_variation_t weight{HB_TAG('w','g','h','t'),
                        style.weight ? float(style.weight) : 400.f};
                    hb_font_set_variations(font.get(), &weight, 1);
                    scale = std::abs(float(style.height)) / em;
                }
                Glyph g{p.point, p.style, baseline, scale, std::uint32_t(outlines.size() / 8)};
                if (!Encode(encoder.get(), font.get(), g)) return false;
                glyphs.push_back(g);
            }
        }
        for (size_t i = 0; i < glyphs.size(); ++i) Emit(glyphs[i], placements[i]);
        return true;
    }

private:
    struct Glyph {
        char32_t point;
        size_t style;
        float baseline, scale;
        std::uint32_t offset;
        hb_glyph_extents_t bounds{};
    };
    std::vector<NeoStrFontStyle> previous;
    std::vector<Glyph> glyphs;

    void Reset() {
        previous.clear();
        glyphs.clear();
        outlines.clear();
        changed = true;
    }

    bool Encode(hb_gpu_draw_t* encoder, hb_font_t* font, Glyph& glyph) {
        const auto ch = glyph.point;
        if (ch == U' ' || ch == U'\t' || ch == U'\r' || ch == U'\n' || ch == U'\u3000') return true;
        hb_codepoint_t id = 0;
        if (!hb_font_get_nominal_glyph(font, ch, &id) || !id ||
            !hb_gpu_draw_glyph_or_fail(encoder, font, id)) return false;
        auto* blob = hb_gpu_draw_encode(encoder, &glyph.bounds);
        if (!blob) return false;
        unsigned size = 0;
        const char* bytes = hb_blob_get_data(blob, &size);
        // Each signed int16x4 texel is eight bytes. Bound the transient
        // allocation on 32-bit hosts and fall back for oversized frames.
        const bool ok = bytes && size && !(size % 8) && size <= 32 * 1024 * 1024 - outlines.size();
        if (ok) outlines.insert(outlines.end(), bytes, bytes + size);
        hb_gpu_draw_recycle_blob(encoder, blob);
        return ok;
    }

    void Emit(const Glyph& g, const Placement& p) {
        const auto& b = g.bounds;
        if (!b.width || !b.height) return;
        for (int corner : {0, 1, 2, 1, 2, 3}) {
            const bool right = corner & 2;
            const bool top = corner & 1;
            const float u = float(b.x_bearing + (right ? b.width : 0));
            const float v = float(b.y_bearing + (top ? 0 : b.height));
            vertices.push_back({p.x + u * g.scale, p.y + g.baseline - v * g.scale, u, v,
                right ? 1.f : -1.f, top ? -1.f : 1.f, 1.f / g.scale, g.offset, p.argb});
        }
    }
};
