#include "NeoStrCore.h"
#include "NeoStrRendererOpenType.h"
#include <cstdio>
#include <cstdlib>

#define Check(test) do { if (!(test)) { std::fprintf(stderr, "OpenType test failed at line %d\n", __LINE__); std::abort(); } } while (0)

#include "NeoStrFontFolder.h"

struct Target : NeoStrFrameSink<NeoStrHarfBuzzBatch>, NeoStrAdapter {
    std::string events;
    std::u32string points;
    bool accept = true, changed = false, tinted = false;
    size_t vertices = 0;
    bool Submit(NeoStrHarfBuzzBatch& frame) override {
        events += 'T';
        Check(frame.width > 0 && frame.height > 0);
        points.clear();
        for (const auto& p : frame.placements) points += p.point;
        changed = frame.changed;
        vertices = frame.vertices.size();
        for (const auto& v : frame.vertices) {
            Check(v.offset < frame.outlines.size() / 8);
            Check(std::isfinite(v.x) && std::isfinite(v.y) && v.unitsPerPixel > 0);
            tinted |= v.argb == 0x80ffffff;
        }
        return accept;
    }
    std::uint32_t ResolveIcon(ControlParams&) override { return 7; }
    void DrawIcon(std::uint32_t id, int, int, int side, bool) override {
        Check(id == 7 && side > 0);
        events += 'I';
    }
    void Finish() override { events += 'F'; }
};

int main(int argc, char** argv) {
    Check(argc == 3);
    Target target;
    {
        NeoStrFontFolder folder(argv[1]);
        const auto& dir = folder.path;
        Check(NeoStrFontFiles(dir).size() == 4 && NeoStrFontFiles(dir, true).size() == 5);
        Check(NeoStrFontFiles(dir / "missing").empty() && NeoStrFontFiles({}).empty());
        NeoStrRendererOpenType files(target);
        Check(files.AddFonts(dir) == 1 && files.AddFonts(dir) == 0);
        Check(files.Measure(U'A', {U"Arial", -32}).width > 0);
        NeoStrRendererOpenType single(target);
        Check(single.AddFonts(dir / "other.dat") == 1);
        const auto fonts = std::filesystem::path(argv[1]).parent_path();
        if (std::filesystem::exists(fonts / "arialbd.ttf")) {
            Check(std::filesystem::copy_file(fonts / "arialbd.ttf", dir / "bold.ttf"));
            Check(files.AddFonts(dir) == 1 && files.AddFonts(dir) == 0);
        }
        if (std::filesystem::exists(fonts / "msyh.ttc")) {
            Check(files.AddFonts(fonts / "msyh.ttc") > 1);
            Check(files.AddFonts(fonts / "msyh.ttc") == 0);
            const auto zh = files.Measure(U'W', {U"微软雅黑", -40});
            const auto en = files.Measure(U'W', {U"Microsoft YaHei", -40});
            Check(zh.width == en.width && zh.height == en.height);
            Check(zh.height != files.Measure(U'W', {U"Arial", -40}).height);
        }
    }
    NeoStrRendererOpenType renderer(target);
    Check(!renderer.Begin(40, 40));
    auto* latin = hb_blob_create_from_file_or_fail(argv[1]);
    auto* cjk = hb_blob_create_from_file_or_fail(argv[2]);
    Check(latin && cjk);
    Check(!renderer.AddFont(U"Missing", hb_blob_get_empty()));
    Check(!renderer.AddFont(U"Invalid", latin, 99));
    Check(renderer.AddFont(U"Latin", latin) && renderer.AddFont(U"CJK", cjk));
    hb_blob_destroy(latin);
    hb_blob_destroy(cjk);
    const NeoStrFontStyle style{U"Latin", -32};
    const NeoStrFontStyle east{U"CJK", -32};
    Check(renderer.PointHeight(24) == -32 && renderer.PointHeight(11) == -15);
    Check(renderer.PointHeight(-11) == 15 && renderer.PointHeight(0) == 0);
    Check(renderer.Measure(U'W', style).width > renderer.Measure(U'i', style).width);
    Check(renderer.Measure(U'\n', style).width == 0);
    Check(renderer.Measure(U'\u3000', style).width == 32);
    Check(renderer.Measure(U'文', style).width == renderer.Measure(U'文', east).width);
    Check(renderer.Measure(U'文', style).width == 32 && renderer.Metrics(east).descent > 0);
    Check(renderer.Measure(U'文', {U"CJK", -48}).width == 48);
    Check(!renderer.Begin(0, 80) && !renderer.Submit());
    renderer.SetAnimating(true);
    WordBreakHandler words;
    NeoStrCore text(renderer, target, words, style, 0xffffffff, 0);
    text.SetBorderOffset(2, 32);
    const NeoStrRect area{0, 0, 500, 100};
    NeoStrCore::RenderOptions options;
    text.GetFormat(U"[C=128,255,255,255]A[!C]文[ICon=7][F=CJK][Remark=2,かな]文字");
    const auto bounds = text.CalculateRange(&area);
    Check(bounds.maxWidth > 0 && bounds.totalHeight > 0);
    Check(text.RenderPerChar(&area, options));
    Check(target.events == "TIF" && target.changed && target.tinted);
    Check(target.points.find(U"かな") != std::u32string::npos);
    Check(target.vertices == 6 * 6);
    target.events.clear();
    target.accept = false;
    Check(!text.RenderPerChar(&area, options));
    Check(target.events == "T" && !target.changed);
    target.accept = true;
    Check(text.RenderPerChar(&area, options) && target.changed);
    renderer.SetAnimating(false);
    for (auto raw : {U"[U]AZ", U"[StrikeOut]AZ", U"[U][StrikeOut]AZ"}) {
        text.GetFormat(raw);
        text.CalculateRange(&area);
        Check(text.RenderPerChar(&area, options) && target.vertices == 24);
    }
    text.GetFormat(U"[B][I]A[/I][/B][Size=18]文\U0010ffff");
    text.CalculateRange(&area);
    Check(text.RenderPerChar(&area, options) && target.vertices == 18);
    Check(target.points == U"A文\U0010ffff");
    std::puts("OpenType measurement, fallback, formatting and native submission passed");
}
