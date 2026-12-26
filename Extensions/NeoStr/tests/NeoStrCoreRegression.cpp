// Deliberately compile without Windows, GDI+ or the Fusion SDK.
#include "NeoStrCore.h"
#include <cassert>

struct RecordingRenderer : NeoStrRenderer {
    int begins = 0;
    std::wstring text;
    std::vector<NeoStrFontStyle> styles;
    std::vector<std::uint32_t> colors;
    NeoStrFontStyle current;
    int PointHeight(int points) const override { return -points; }
    CharSize Measure(wchar_t, const NeoStrFontStyle& font) override {
        return {std::abs(font.height) / 2, std::abs(font.height)};
    }
    NeoStrFontMetrics Metrics(const NeoStrFontStyle&) override { return {3, 1}; }
    bool Begin(int width, int height) override {
        ++begins;
        text.clear();
        styles.clear();
        colors.clear();
        return width > 0 && height > 0;
    }
    void SelectFont(const NeoStrFontStyle& font) override { current = font; }
    void Draw(wchar_t ch, float, float, std::uint32_t color, const CharSize*) override {
        text += ch;
        styles.push_back(current);
        colors.push_back(color);
    }
    bool Submit(NeoStrTextureSink& sink) override {
        const std::uint8_t pixel[] = {5, 10, 15, 20};
        return sink.Submit({pixel, 1, 1, 4});
    }
};

struct RecordingAdapter : NeoStrAdapter {
    std::string events;
    bool accept = true;
    std::uint32_t ResolveIcon(ControlParams& params) override {
        assert(params.size() == 2 && params.front() == L"frame" && params.back() == L"dir");
        return 42;
    }
    bool Submit(const NeoStrTexture& texture) override {
        assert(texture.pixels[3] == 20);
        events += 'T';
        return accept;
    }
    void DrawIcon(std::uint32_t id, int, int, int size, bool) override {
        assert(id == 42 && size == 10);
        events += 'I';
    }
    void Finish() override { events += 'F'; }
};

int main() {
    RecordingRenderer renderer;
    RecordingAdapter adapter;
    WordBreakHandler words;
    NeoStrCore core(renderer, adapter, words, {L"Default", -20}, 0xff203040, 0);
    NeoStrCore::RenderOptions options;
    const NeoStrRect bounds{0, 0, 300, 100};
    auto render = [&](const wchar_t* raw) {
        adapter.events.clear();
        core.GetFormat(raw);
        core.CalculateRange(&bounds);
        const auto submitted = core.RenderPerChar(&bounds, options);
        assert(submitted == adapter.accept);
    };
    render(L"[B][s=+2][C=#80010203]A[/s]B[/b][/C]C");
    assert(renderer.text == L"ABC" && adapter.events == "TF");
    assert(renderer.styles[0].weight == 700 && renderer.styles[0].height == -22);
    assert(renderer.styles[1].weight == 700 && renderer.styles[1].height == -20);
    assert(renderer.styles[2].weight == 400 && renderer.colors[2] == 0xff203040);
    assert(renderer.colors[0] == 0x80010203 && renderer.colors[1] == 0x80010203);
    render(L"[^][B]A[!^][I]B[!]C");
    assert(renderer.styles[0].weight == 400 && renderer.styles[1].italic && !renderer.styles[2].italic);
    render(L"A\r\n[Size=16]B\n[!]C");
    assert(renderer.text == L"ABC" && renderer.styles[1].height == -16 && renderer.styles[2].height == -20);

    render(L"[Font=Other][F=!]A[/F]B[/Font]C");
    assert(renderer.styles[0].face == L"Default" && renderer.styles[1].face == L"Other");
    render(L"[Weight=600]A[w=+100]B[/W]C[W=-200]D[w=!]E[/W][/W][/Weight]F");
    assert(renderer.styles[0].weight == 600 && renderer.styles[1].weight == 700);
    assert(renderer.styles[2].weight == 600 && renderer.styles[3].weight == 400);
    assert(renderer.styles[4].weight == 400 && renderer.styles[5].weight == 400);
    render(L"[StrikeOut]A[!S]B[/!S][S=12]C");
    assert(renderer.styles[0].strikeOut && !renderer.styles[1].strikeOut);
    assert(renderer.styles[2].strikeOut && renderer.styles[2].height == -12);
    render(L"[C=16,32,48]A[C=+#00000001]B[C=!]C");
    assert(renderer.colors[0] == 0xff102030 && renderer.colors[1] == 0xff102031);
    assert(renderer.colors[2] == 0xff203040);
    render(L"[/b][!I][U][!]Z");
    assert(renderer.text == L"Z" && !renderer.styles[0].underline);

    const auto frames = renderer.begins;
    const auto annotated = L"[Remark=2,[U]Hi]AB[ICon=dir, frame]";
    render(annotated);
    assert(renderer.begins == frames + 1 && adapter.events == "TIF");
    assert(renderer.text == L"AB\u3000Hi" && renderer.styles.back().height == -10);
    assert(renderer.styles.back().underline);
    options.visibleRatio = 0;
    render(annotated);
    assert(renderer.text.empty() && adapter.events == "TF");
    options.visibleRatio = 1;
    adapter.accept = false;
    render(annotated);
    assert(adapter.events == "T");
    adapter.accept = true;
    render(L"A[Trigger=x]B[/Trigger]");
    options.visibleRatio = 0;
    render(L"A[Trigger=x]B[/Trigger]");
    assert(core.OverlapTrigger(11, 1) == static_cast<size_t>(-1));
    return 0;
}
