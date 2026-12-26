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

static void CheckFormatScopes() {
    NeoStrFormatDefinitions formats;
    assert(formats.DefineFormat(L"Effect=[Shake=X,0.1][Align=1][CharOffsetY=0.25]"
        L"[RemarkOffsetX=0.5][IConScale=2][IConResample=1]"));
    NeoStrFormats runs;
    NeoStrFormatParser parser(runs, {}, 0, 0, {}, {}, formats);
    std::wstring raw = L"A\r\n[Effect]B[/Effect][Tag=mark]C";
    std::wstring filtered(raw.size(), L'\0');
    parser.Parse(raw.data(), raw.size(), filtered.data(), 0, 0, 0);
    assert(std::wstring_view(filtered.c_str()) == L"A\r\nBC");
    assert(runs.tagFormat.at(0).rawStart == raw.find(L"[Tag"));
    assert(runs.tagFormat[0].start == 2 && runs.tagFormat[0].startWithNewLine == 4);
    assert(runs.bShake && runs.shakeFormat.at(1).shakeControl.amplitude == 0.1);
    assert(runs.shakeFormat.at(2).shakeControl.shakeType == NeoStrFormats::ShakeType::ShakeType_None);
    assert(runs.alignFormat.at(1).dwDTFlags == 1 && runs.alignFormat.at(2).dwDTFlags == 0);
    assert(runs.charOffsetFormat.at(1).charOffsetDisplay.charOffsetY == 0.25f);
    assert(runs.charOffsetFormat.at(2).charOffsetDisplay.charOffsetY == 0);
    assert(runs.remarkDisplayFormat.at(1).remarkDisplay.remarkOffsetX == 0.5f);
    assert(runs.remarkDisplayFormat.at(2).remarkDisplay.remarkOffsetX == 0);
    assert(runs.iConDisplayFormat.at(1).iConDisplay.iConScale == 2);
    assert(runs.iConDisplayFormat.at(1).iConDisplay.iConResample);
    assert(runs.iConDisplayFormat.at(2).iConDisplay.iConScale == 1);
    assert(!runs.iConDisplayFormat.at(2).iConDisplay.iConResample);
}

int main() {
    CheckFormatScopes();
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

    assert(core.DefineFormat(L" Title = [Font=Arial] [Size=24][B][Color=#FFFF8000]"));
    assert(core.DefineFormat(L"Note=[Size=-2][Italic][C=#FF808080]"));
    render(L"[C=#FF00FF00][Title]A[Note]B[/note]C[/TITLE]D[/C]E");
    assert(renderer.text == L"ABCDE");
    assert(renderer.styles[0].face == L"Arial" && renderer.styles[0].height == -24);
    assert(renderer.styles[0].weight == 700 && renderer.colors[0] == 0xffff8000);
    assert(renderer.styles[1].height == -22 && renderer.styles[1].italic);
    assert(renderer.colors[1] == 0xff808080 && renderer.styles[2] == renderer.styles[0]);
    assert(renderer.colors[2] == 0xffff8000 && renderer.colors[3] == 0xff00ff00);
    assert(renderer.styles[3].face == L"Default" && renderer.colors[4] == 0xff203040);
    // Fusion can change the base color after layout, without changing the text.
    render(L"A[!]B");
    core.SetArgb(0xff112233);
    assert(core.RenderPerChar(&bounds, options));
    assert(renderer.colors[0] == 0xff112233 && renderer.colors[1] == 0xff112233);
    render(L"[Title]A[/Title]B");
    core.SetArgb(0xff445566);
    assert(core.RenderPerChar(&bounds, options));
    assert(renderer.colors[0] == 0xffff8000 && renderer.colors[1] == 0xff445566);
    render(L"[Title]A");
    core.SetArgb(0xff203040);
    assert(core.RenderPerChar(&bounds, options));
    assert(renderer.colors[0] == 0xffff8000);

    render(L"[B][Note][Note]A[/Note]B[/Note]C");
    assert(renderer.styles[0].height == -16 && renderer.styles[1].height == -18);
    assert(renderer.styles[2].height == -20 && renderer.styles[2].weight == 700);
    render(L"[^][Title]A[/Title][^=Title][Title]B[/Title][!^]C");
    assert(renderer.styles[0].weight == 400 && renderer.styles[1].weight == 700);
    assert(renderer.styles[2].weight == 400);
    render(L"[I][Title]A[!]B[/Title]C");
    assert(renderer.styles[0].italic && !renderer.styles[1].italic);
    assert(renderer.styles[2].weight == 400 && renderer.colors[2] == 0xff203040);
    render(L"[U][Note][/I][/I][/I][/B]A[/Title][/Note]B[/U]C");
    assert(renderer.styles[0].underline && renderer.styles[1].underline);
    assert(!renderer.styles[2].underline);

    for (auto invalid : {L"Title", L"=[]", L"b=[U]", L"Tag=[U]", L"Title=[Tag=x]",
        L"Title=[B]text", L"Title=[ICon=x]", L"Title=[!]", L"Title=[/B]", L"Title=[B",
        L"Title=[Note]", L"Title=[Title]", L"Title=[Font=[B]]", L"Title=[B][unknown]"}) {
        assert(!core.DefineFormat(invalid));
    }
    const auto sameText = L"[Title]A[/Title]B";
    render(sameText);
    assert(renderer.styles[0].weight == 700);
    assert(core.DefineFormat(L"TITLE=[W=500][U]"));
    render(sameText);
    assert(renderer.styles[0].weight == 500 && renderer.styles[0].underline);
    assert(renderer.styles[1].weight == 400 && !renderer.styles[1].underline);
    render(L"[Remark=2,[Title]Hi[/Title]]AB");
    assert(renderer.text == L"ABHi" && renderer.styles.back().weight == 500);
    try {
        core.GetFormat(L"[Title]ABC[/Title]", 0, true,
            FORMAT_OPERATION_GetRawStringByFilteredStringLength, 2);
        assert(false);
    } catch (const NeoStrFormatException& error) {
        assert(error.GetFlag() == FORMAT_OPERATION_GetRawStringByFilteredStringLength);
        assert(std::wstring_view(core.GetRawText()) == L"[Title]AB");
    }
    core.GetFormat(sameText, 0);
    assert(std::wstring_view(core.GetText()) == L"AB");
    assert(core.DefineFormat(L"Title="));
    core.GetFormat(sameText, 0);
    assert(std::wstring_view(core.GetText()) == sameText);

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
