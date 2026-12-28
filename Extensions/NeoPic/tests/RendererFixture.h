#pragma once

#include "../../_DeLib/NeoPicRenderer.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool passed, int line) {
    if (passed) return;
    std::fprintf(stderr, "NeoPic regression at line %d\n", line);
    std::abort();
}
#define CHECK(...) check((__VA_ARGS__), __LINE__)

struct Image final : NeoPicTexture {
    int id, w, h;
    mutable int queries = 0;
    Image(int id, int w, int h) : id(id), w(w), h(h) {}
    Size GetSize() const override { return {w, h}; }
    bool IsValid() const override { return w > 0 && h > 0; }
    bool IsHardware() const override { return id >= 100; }
    bool IsTransparent() const override { ++queries; return id == 0; }
    SurfaceMemUsage GetEstimateMemUsage() const override {
        return IsHardware() ? SurfaceMemUsage{0, 5} : SurfaceMemUsage{3, 0};
    }
};

struct Recorder final : NeoPicRenderer {
    struct Call { int id; Rect area; bool stretch; };
    std::vector<Call> calls;
    Size target{};
    int began = 0, ended = 0, snapshots = 0;
    bool failBegin = false, failDraw = false, failCopy = false;
    int screenX = 0, screenY = 0;
    Transform last{};

    int mirrors = 0, drawn = -1;
    bool failMirror = false;

    NeoPicTextureHandle Mirror(const NeoPicTexture& src, bool horizontal) override {
        ++mirrors;
        if (failMirror) return {};
        const auto& image = static_cast<const Image&>(src);
        return std::make_shared<Image>(image.id ^ (horizontal ? 1 : 2), image.w, image.h);
    }
    void Draw(const NeoPicTexture& source, int x, int y, const Transform& t) override {
        drawn = static_cast<const Image&>(source).id;
        screenX = x;
        screenY = y;
        last = t;
    }
    void WithTransformedBitmap(const NeoPicTexture&, const Transform&, const BitmapCallback&) override { std::abort(); }
    NeoPicTextureHandle OffsetImage(const NeoPicTexture&, int, int, bool) override { std::abort(); }
    NeoPicTextureHandle Mosaic(const NeoPicTexture&, Size) override { std::abort(); }
    bool Begin(Size size) override {
        if (failBegin) return false;
        ++began;
        calls.clear();
        target = size;
        return true;
    }
    bool DrawTile(const NeoPicTexture& source, Rect area, bool stretch) override {
        CHECK(began == ended + 1);
        calls.push_back({static_cast<const Image&>(source).id, area, stretch});
        return !failDraw;
    }
    void End() noexcept override { ++ended; }
    NeoPicTextureHandle Snapshot() override {
        CHECK(began == ended);
        if (failCopy) return {};
        return std::make_shared<Image>(++snapshots, target.width, target.height);
    }
};
