#pragma once

#include "NeoStrLayout.h"
#include <hb-gpu.h>
#include <hb-ot.h>
#include <algorithm>
#include <cmath>
#include <limits>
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
    int width = 0, height = 0;
    bool changed = false;

    void Begin(int w = 0, int h = 0) {
        width = w;
        height = h;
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

    struct Source {
        hb_font_t* font = nullptr; // Borrowed, scaled to units per em.
        hb_codepoint_t glyph = 0;
        float baseline = 0;
    };

    // The Windows compatibility path supplies a new face per style run.
    template<class Open>
    bool Build(Open open) {
        std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)> font(nullptr, hb_font_destroy);
        const NeoStrFontStyle* current = nullptr;
        float baseline = 0;
        return BuildResolved([&](const NeoStrFontStyle& style, char32_t ch) -> Source {
            if (current != &style) {
                if (style.underline || style.strikeOut) return {};
                auto* face = open(style, baseline);
                if (!face) return {};
                font.reset(hb_font_create(face));
                hb_face_destroy(face);
                if (!font || font.get() == hb_font_get_empty()) return {};
                hb_ot_font_set_funcs(font.get());
                const hb_variation_t weight{HB_TAG('w','g','h','t'),
                    style.weight ? float(style.weight) : 400.f};
                hb_font_set_variations(font.get(), &weight, 1);
                current = &style;
            }
            hb_codepoint_t id = 0;
            hb_font_get_nominal_glyph(font.get(), ch, &id);
            return {font.get(), id, baseline};
        });
    }

    // Resolve each new point with the same font selection used for measurement.
    // Position and tint can change without rebuilding the active prefix.
    template<class Resolve>
    bool BuildResolved(Resolve resolve) {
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
            for (size_t i = glyphs.size(); i < placements.size(); ++i) {
                const auto& p = placements[i];
                if (p.style >= styles.size()) return false;
                const auto& style = styles[p.style];
                if (!style.height) return false;
                const auto source = resolve(style, p.point);
                if (!source.font) return false;
                const auto em = hb_face_get_upem(hb_font_get_face(source.font));
                if (!em) return false;
                Glyph g{p.point, p.style, source.baseline, std::abs(float(style.height)) / em};
                if (!Encode(encoder.get(), source, style, g)) return false;
                glyphs.push_back(g);
            }
        }
        for (size_t i = 0; i < glyphs.size(); ++i) {
            Emit(glyphs[i], glyphs[i].outline, placements[i]);
            Emit(glyphs[i], glyphs[i].lines, placements[i]);
        }
        return true;
    }

private:
    struct Shape {
        std::uint32_t offset = 0;
        hb_glyph_extents_t bounds{};
    };
    struct Glyph {
        char32_t point;
        size_t style;
        float baseline, scale;
        Shape outline{}, lines{};
    };
    std::vector<NeoStrFontStyle> previous;
    std::vector<Glyph> glyphs;

    void Reset() {
        previous.clear();
        glyphs.clear();
        outlines.clear();
        changed = true;
    }

    bool Encode(hb_gpu_draw_t* encoder, Source source, const NeoStrFontStyle& style, Glyph& glyph) {
        const auto ch = glyph.point;
        if (!ch || ch == U'\t' || ch == U'\r' || ch == U'\n') return true;
        if (ch != U' ' && ch != U'\u3000' && ch != U'\u00a0') {
            if (!source.glyph || !hb_gpu_draw_glyph_or_fail(encoder, source.font, source.glyph)
                || !Store(encoder, glyph.outline)) return false;
        }
        if (!style.underline && !style.strikeOut) return true;
        const float width = std::round(hb_font_get_glyph_h_advance(source.font, source.glyph)
            * glyph.scale) / glyph.scale;
        if (width <= 0) return true;
        // Separate contours prevent the glyph and strikeout from cancelling.
        const auto em = hb_face_get_upem(hb_font_get_face(source.font));
        hb_gpu_draw_set_scale(encoder, em, em);
        auto line = [&](hb_ot_metrics_tag_t offset, hb_ot_metrics_tag_t size) {
            hb_position_t pos = 0, thick = 0;
            hb_ot_metrics_get_position_with_fallback(source.font, offset, &pos);
            hb_ot_metrics_get_position_with_fallback(source.font, size, &thick);
            const auto height = (std::max)(1.f / glyph.scale, std::abs(float(thick)));
            hb_draw_state_t state = HB_DRAW_STATE_DEFAULT;
            hb_draw_rectangle(hb_gpu_draw_get_funcs(encoder), encoder, &state, 0, pos - height / 2,
                width, height, std::numeric_limits<float>::quiet_NaN());
        };
        if (style.underline) line(HB_OT_METRICS_TAG_UNDERLINE_OFFSET, HB_OT_METRICS_TAG_UNDERLINE_SIZE);
        if (style.strikeOut) line(HB_OT_METRICS_TAG_STRIKEOUT_OFFSET, HB_OT_METRICS_TAG_STRIKEOUT_SIZE);
        return Store(encoder, glyph.lines);
    }

    bool Store(hb_gpu_draw_t* encoder, Shape& shape) {
        shape.offset = std::uint32_t(outlines.size() / 8);
        auto* blob = hb_gpu_draw_encode(encoder, &shape.bounds);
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

    void Emit(const Glyph& g, const Shape& shape, const Placement& p) {
        const auto& b = shape.bounds;
        if (!b.width || !b.height) return;
        for (int corner : {0, 1, 2, 1, 2, 3}) {
            const bool right = corner & 2;
            const bool top = corner & 1;
            const float u = float(b.x_bearing + (right ? b.width : 0));
            const float v = float(b.y_bearing + (top ? 0 : b.height));
            vertices.push_back({p.x + u * g.scale, p.y + g.baseline - v * g.scale, u, v,
                right ? 1.f : -1.f, top ? -1.f : 1.f, 1.f / g.scale, shape.offset, p.argb});
        }
    }
};
