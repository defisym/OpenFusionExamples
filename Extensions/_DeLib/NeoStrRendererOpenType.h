#pragma once

#include "NeoStrAdapter.h"
#include "NeoStrRenderer.h"
#include "NeoStrHarfBuzzBatch.h"

// Platform-neutral OpenType metrics and drawing. Font bytes and the render
// target come from the host. Each instance belongs to one drawing thread.
class NeoStrRendererOpenType final : public NeoStrRenderer {
    using Font = std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)>;
    struct Face {
        std::u32string family;
        Font font;
        int weight;
        bool italic, variable;
        int activeWeight = 0;
        bool activeItalic = false;
        hb_position_t ascent = 0, descent = 0, spacing = 0;

        void Configure(int requested, bool slant) {
            if (requested == activeWeight && slant == activeItalic) return;
            activeWeight = requested;
            activeItalic = slant;
            auto* f = font.get();
            if (variable) {
                const hb_variation_t axis{HB_TAG('w','g','h','t'), float(requested)};
                hb_font_set_variations(f, &axis, 1);
            }
            const auto bold = !variable && requested >= 600 && weight < 600 ? 0.03f : 0.f;
            hb_font_set_synthetic_bold(f, bold, bold, true);
            hb_font_set_synthetic_slant(f, slant && !italic ? 0.2f : 0.f);
            // GDI character cells use winAscent/winDescent including internal
            // leading. Use the font's horizontal metrics if OS/2 is absent.
            hb_ot_metrics_get_position_with_fallback(f, HB_OT_METRICS_TAG_HORIZONTAL_CLIPPING_ASCENT, &ascent);
            hb_ot_metrics_get_position_with_fallback(f, HB_OT_METRICS_TAG_HORIZONTAL_CLIPPING_DESCENT, &descent);
            descent = std::abs(descent);
            hb_font_extents_t extents{};
            hb_font_get_h_extents(f, &extents);
            spacing = extents.ascender - extents.descender + extents.line_gap;
        }
    };
    struct Selection {
        NeoStrHarfBuzzBatch::Source source;
        CharSize size;
        NeoStrFontMetrics metrics;
    };

    NeoStrFrameSink<NeoStrHarfBuzzBatch>& sink;
    std::vector<Face> fonts;
    NeoStrHarfBuzzBatch batch;
    bool active = false;
    bool animating = false;

    // Resolve by family first, then prefer the closest real style. Fallback
    // families keep registration order. Never rewrite the core's code points.
    Selection Select(char32_t ch, const NeoStrFontStyle& style) {
        if (fonts.empty() || !style.height) return {};
        const int weight = style.weight ? std::clamp(style.weight, 1, 1000) : 400;
        const bool control = !ch || ch == U'\r' || ch == U'\n' || ch == U'\t';
        Face* best = nullptr;
        hb_codepoint_t glyph = 0;
        int distance = 0;
        auto find = [&](char32_t point) {
            for (auto& candidate : fonts) {
                const bool named = candidate.family == style.face;
                if (best && !named && best->family != candidate.family) continue;
                const int score = (named ? 0 : 2000) + (candidate.italic == style.italic ? 0 : 1000)
                    + (candidate.variable ? 0 : std::abs(weight - candidate.weight));
                if (best && score >= distance) continue;
                hb_codepoint_t id = 0;
                if (!control && !hb_font_get_nominal_glyph(candidate.font.get(), point, &id)) continue;
                best = &candidate;
                distance = score;
                glyph = id;
                if (!score) break;
            }
        };
        find(ch);
        if (!best && (ch == U'\u3000' || ch == U'\u00a0')) find(U' ');
        if (!best) find(U'\ufffd');
        if (!best) find(U'?');
        if (!best) return {};
        best->Configure(weight, style.italic);
        auto* font = best->font.get();
        const float height = std::abs(float(style.height));
        const float scale = height / hb_face_get_upem(hb_font_get_face(font));
        const long ascent = std::lround(best->ascent * scale);
        const long descent = std::lround(best->descent * scale);
        const long cell = ascent + descent;
        const long gap = (std::max)(0L, std::lround(best->spacing * scale) - cell);
        const long advance = control ? 0 : ch == U'\u3000' ? std::lround(height)
            : std::lround(hb_font_get_glyph_h_advance(font, glyph) * scale);
        return {{font, glyph, float(ascent)}, {advance, cell}, {descent, gap}};
    }

public:
    explicit NeoStrRendererOpenType(NeoStrFrameSink<NeoStrHarfBuzzBatch>& sink) : sink(sink) {}

    // Register faces before constructing NeoStrCore, which measures the base
    // style in its constructor. hb_font_create retains the face and its blob.
    bool AddFace(std::u32string family, hb_face_t* face, int weight = 400, bool italic = false) {
        if (active || !face || !hb_face_get_glyph_count(face) || !hb_face_get_upem(face)) return false;
        Font font(hb_font_create(face), hb_font_destroy);
        if (!font || font.get() == hb_font_get_empty()) return false;
        hb_ot_font_set_funcs(font.get());
        hb_ot_var_axis_info_t info{};
        const bool variable = hb_ot_var_find_axis_info(face, HB_TAG('w','g','h','t'), &info);
        fonts.push_back({std::move(family), std::move(font), std::clamp(weight, 1, 1000), italic, variable});
        batch = {};
        return true;
    }

    bool AddFont(std::u32string family, hb_blob_t* bytes, unsigned index = 0,
        int weight = 400, bool italic = false) {
        if (!bytes || index >= hb_face_count(bytes)) return false;
        std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face(hb_face_create(bytes, index), hb_face_destroy);
        return AddFace(std::move(family), face.get(), weight, italic);
    }

    CharSize Measure(char32_t ch, const NeoStrFontStyle& style) override { return Select(ch, style).size; }
    NeoStrFontMetrics Metrics(const NeoStrFontStyle& style) override { return Select(0, style).metrics; }

    // Static text only needs the completed target. The host can opt into
    // prefix reuse for an active shake or reveal, and drop it when finished.
    void SetAnimating(bool value) {
        animating = value;
        if (!value && !active) batch = {};
    }

    bool Begin(int width, int height) override {
        active = !fonts.empty() && width > 0 && height > 0;
        if (active) batch.Begin(width, height);
        return active;
    }

    void SelectFont(const NeoStrFontStyle& style) override { batch.SelectFont(style); }
    void Draw(char32_t ch, float x, float y, std::uint32_t argb, const CharSize*) override {
        batch.Draw(ch, x, y, argb);
    }
    bool Submit() override {
        if (!active) return false;
        active = false;
        const bool ok = batch.BuildResolved([&](const NeoStrFontStyle& style, char32_t ch) {
            return Select(ch, style).source;
        }) && sink.Submit(batch);
        if (!ok || !animating) batch = {};
        return ok;
    }
};
