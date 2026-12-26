// Deliberately compile without Windows, GDI+ or the Fusion SDK.
#include "NeoStrCore.h"
#include "HotSpot.h"
#include "NeoStrString.h"
#include <cassert>

// A native frame for this fixture is the recorded text, with no pixel storage.
struct RecordingRenderer : NeoStrRenderer {
    NeoStrFrameSink<std::u32string>& sink;
    explicit RecordingRenderer(NeoStrFrameSink<std::u32string>& sink) : sink(sink) {}
    int begins = 0;
    std::u32string text;
    std::vector<NeoStrFontStyle> styles;
    std::vector<std::uint32_t> colors;
    NeoStrFontStyle current;
    int PointHeight(int points) const override { return -points; }
    CharSize Measure(char32_t, const NeoStrFontStyle& font) override {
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
    void Draw(char32_t ch, float, float, std::uint32_t color, const CharSize*) override {
        text += ch;
        styles.push_back(current);
        colors.push_back(color);
    }
    bool Submit() override { return sink.Submit(text); }
};

struct RecordingAdapter : NeoStrAdapter, NeoStrFrameSink<std::u32string> {
    std::string events;
    std::u32string submitted;
    bool accept = true;
    std::uint32_t ResolveIcon(ControlParams& params) override {
        assert(params.size() == 2 && params.front() == U"frame" && params.back() == U"dir");
        return 42;
    }
    bool Submit(std::u32string& frame) override {
        submitted = frame;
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
    assert(formats.DefineFormat(U"Effect=[Shake=X,0.1][Align=1][CharOffsetY=0.25]"
        U"[RemarkOffsetX=0.5][IConScale=2][IConResample=1]"));
    NeoStrFormats runs;
    NeoStrFormatParser parser(runs, {}, 0, 0, {}, {}, formats);
    std::u32string raw = U"A\r\n[Effect]B[/Effect][Tag=mark]C";
    std::u32string filtered;
    parser.Parse(raw, filtered, 0);
    assert(std::u32string_view(filtered.c_str()) == U"A\r\nBC");
    assert(runs.tagFormat.at(0).rawStart == raw.find(U"[Tag"));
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
    int x = 9, y = 13;
    UpdateHotSpot(HotSpotPos::CUSTOM, 31, 40, x, y);
    assert(x == 9 && y == 13);
    UpdateHotSpot(HotSpotPos::MB, 31, 40, x, y);
    assert(x == 15 && y == 40);
    constexpr std::u16string_view sample = u"[x[y]][z]a\\[";
    assert(NeoStrString::Padding(sample) == std::u16string(9, 0x25a1) + u"a\\[");
    assert(NeoStrString::NonCommandOffset(sample, 0) == 9);
    assert(NeoStrString::NonCommandOffset(sample, 10) == 2);
    assert(NeoStrString::NonCommandOffset(std::wstring_view(L"[a]b"), 0) == 3);
    CheckFormatScopes();
    RecordingAdapter adapter;
    RecordingRenderer renderer(adapter);
    WordBreakHandler words;
    NeoStrCore core(renderer, adapter, words, {U"Default", -20}, 0xff203040, 0);
    NeoStrCore::RenderOptions options;
    const NeoStrRect bounds{0, 0, 300, 100};
    auto render = [&](const char32_t* raw) {
        adapter.events.clear();
        core.GetFormat(raw);
        core.CalculateRange(&bounds);
        const auto submitted = core.RenderPerChar(&bounds, options);
        assert(submitted == adapter.accept && adapter.submitted == renderer.text);
    };
    static_assert(!WordBreakHandler::NotEmpty(U"\t \u0085\u00a0\u1680\u180e\u2000\u200a"
        U"\u2028\u2029\u202f\u205f\u3000"));
    static_assert(WordBreakHandler::NotEmpty(U"\U00013000"));
    static_assert(!WordBreakHandler::WordBreak(U'\U00010041'));
    static_assert(WordBreakHandler::WordBreak(U'\u03b1'));
    render(U"A[B]\U0001f600[/B]Z");
    assert(renderer.text == U"A\U0001f600Z" && renderer.styles.size() == 3);
    assert(renderer.styles[1].weight == 700 && renderer.styles[2].weight == 400);
    assert(core.GetCharPos(2).x == 20 && core.GetCharPos(3).x == -1);
    assert(core.RawIndex(1) == 4 && core.RawIndex(2) == 9 && core.RawIndex(3) == 10);
    assert(core.RawPrefixEnd(2) == 5 && core.RawPrefixEnd(0) == 0);
    assert(core.RawIndex(4) == std::u32string_view::npos);
    render(U"\\[\U00020000[ICon=dir,frame]Z");
    assert(core.RawIndex(0) == 0 && core.RawPrefixEnd(1) == 2 && core.RawIndex(1) == 2);
    assert(core.RawIndex(2) == 3 && core.RawPrefixEnd(3) == core.GetRawText().find(U'Z'));
    assert(core.DefineFormat(U"\U0001f680=[Font=A\U00020000][I]"));
    render(U"[\U0001f680]\U0001f601[/\U0001f680]a");
    assert(renderer.styles[0].face == U"A\U00020000" && !renderer.styles[1].italic);
    render(U"[Remark=1,\U0001f603]\U00020000");
    assert(renderer.text == U"\U00020000\U0001f603" && renderer.styles.back().height == -10);
    render(U"[B][s=+2][C=#80010203]A[/s]B[/b][/C]C");
    assert(renderer.text == U"ABC" && adapter.events == "TF");
    assert(renderer.styles[0].weight == 700 && renderer.styles[0].height == -22);
    assert(renderer.styles[1].weight == 700 && renderer.styles[1].height == -20);
    assert(renderer.styles[2].weight == 400 && renderer.colors[2] == 0xff203040);
    assert(renderer.colors[0] == 0x80010203 && renderer.colors[1] == 0x80010203);
    render(U"[^][B]A[!^][I]B[!]C");
    assert(renderer.styles[0].weight == 400 && renderer.styles[1].italic && !renderer.styles[2].italic);
    render(U"A\r\n[Size=16]B\n[!]C");
    assert(renderer.text == U"ABC" && renderer.styles[1].height == -16 && renderer.styles[2].height == -20);

    render(U"[Font=Other][F=!]A[/F]B[/Font]C");
    assert(renderer.styles[0].face == U"Default" && renderer.styles[1].face == U"Other");
    render(U"[Weight=600]A[w=+100]B[/W]C[W=-200]D[w=!]E[/W][/W][/Weight]F");
    assert(renderer.styles[0].weight == 600 && renderer.styles[1].weight == 700);
    assert(renderer.styles[2].weight == 600 && renderer.styles[3].weight == 400);
    assert(renderer.styles[4].weight == 400 && renderer.styles[5].weight == 400);
    render(U"[StrikeOut]A[!S]B[/!S][S=12]C");
    assert(renderer.styles[0].strikeOut && !renderer.styles[1].strikeOut);
    assert(renderer.styles[2].strikeOut && renderer.styles[2].height == -12);
    render(U"[C=16,32,48]A[C=+#00000001]B[C=!]C");
    assert(renderer.colors[0] == 0xff102030 && renderer.colors[1] == 0xff102031);
    assert(renderer.colors[2] == 0xff203040);
    render(U"[/b][!I][U][!]Z");
    assert(renderer.text == U"Z" && !renderer.styles[0].underline);

    assert(core.DefineFormat(U" Title = [Font=Arial] [Size=24][B][Color=#FFFF8000]"));
    assert(core.DefineFormat(U"Note=[Size=-2][Italic][C=#FF808080]"));
    render(U"[C=#FF00FF00][Title]A[Note]B[/note]C[/TITLE]D[/C]E");
    assert(renderer.text == U"ABCDE");
    assert(renderer.styles[0].face == U"Arial" && renderer.styles[0].height == -24);
    assert(renderer.styles[0].weight == 700 && renderer.colors[0] == 0xffff8000);
    assert(renderer.styles[1].height == -22 && renderer.styles[1].italic);
    assert(renderer.colors[1] == 0xff808080 && renderer.styles[2] == renderer.styles[0]);
    assert(renderer.colors[2] == 0xffff8000 && renderer.colors[3] == 0xff00ff00);
    assert(renderer.styles[3].face == U"Default" && renderer.colors[4] == 0xff203040);
    // Fusion can change the base color after layout, without changing the text.
    render(U"A[!]B");
    core.SetArgb(0xff112233);
    assert(core.RenderPerChar(&bounds, options));
    assert(renderer.colors[0] == 0xff112233 && renderer.colors[1] == 0xff112233);
    render(U"[Title]A[/Title]B");
    core.SetArgb(0xff445566);
    assert(core.RenderPerChar(&bounds, options));
    assert(renderer.colors[0] == 0xffff8000 && renderer.colors[1] == 0xff445566);
    render(U"[Title]A");
    core.SetArgb(0xff203040);
    assert(core.RenderPerChar(&bounds, options));
    assert(renderer.colors[0] == 0xffff8000);

    render(U"[B][Note][Note]A[/Note]B[/Note]C");
    assert(renderer.styles[0].height == -16 && renderer.styles[1].height == -18);
    assert(renderer.styles[2].height == -20 && renderer.styles[2].weight == 700);
    render(U"[^][Title]A[/Title][^=Title][Title]B[/Title][!^]C");
    assert(renderer.styles[0].weight == 400 && renderer.styles[1].weight == 700);
    assert(renderer.styles[2].weight == 400);
    render(U"[I][Title]A[!]B[/Title]C");
    assert(renderer.styles[0].italic && !renderer.styles[1].italic);
    assert(renderer.styles[2].weight == 400 && renderer.colors[2] == 0xff203040);
    render(U"[U][Note][/I][/I][/I][/B]A[/Title][/Note]B[/U]C");
    assert(renderer.styles[0].underline && renderer.styles[1].underline);
    assert(!renderer.styles[2].underline);

    for (auto invalid : {U"Title", U"=[]", U"b=[U]", U"Tag=[U]", U"Title=[Tag=x]",
        U"Title=[B]text", U"Title=[ICon=x]", U"Title=[!]", U"Title=[/B]", U"Title=[B",
        U"Title=[Note]", U"Title=[Title]", U"Title=[Font=[B]]", U"Title=[B][unknown]"}) {
        assert(!core.DefineFormat(invalid));
    }
    const auto sameText = U"[Title]A[/Title]B";
    render(sameText);
    assert(renderer.styles[0].weight == 700);
    assert(core.DefineFormat(U"TITLE=[W=500][U]"));
    render(sameText);
    assert(renderer.styles[0].weight == 500 && renderer.styles[0].underline);
    assert(renderer.styles[1].weight == 400 && !renderer.styles[1].underline);
    render(U"[Remark=2,[Title]Hi[/Title]]AB");
    assert(renderer.text == U"ABHi" && renderer.styles.back().weight == 500);
    core.GetFormat(U"[Title]ABC[/Title]", 0, true);
    assert(core.RawPrefixEnd(2) == 9);
    assert(core.GetRawText().substr(0, core.RawPrefixEnd(2)) == U"[Title]AB");
    core.GetFormat(sameText, 0);
    assert(std::u32string_view(core.GetText()) == U"AB");
    assert(core.DefineFormat(U"Title="));
    core.GetFormat(sameText, 0);
    assert(std::u32string_view(core.GetText()) == sameText);

    const auto frames = renderer.begins;
    const auto annotated = U"[Remark=2,[U]Hi]AB[ICon=dir, frame]";
    render(annotated);
    assert(renderer.begins == frames + 1 && adapter.events == "TIF");
    assert(renderer.text == U"AB\u3000Hi" && renderer.styles.back().height == -10);
    assert(renderer.styles.back().underline);
    options.visibleRatio = 0;
    render(annotated);
    assert(renderer.text.empty() && adapter.events == "TF");
    options.visibleRatio = 1;
    adapter.accept = false;
    render(annotated);
    assert(adapter.events == "T");
    adapter.accept = true;
    render(U"A[Trigger=x]B[/Trigger]");
    options.visibleRatio = 0;
    render(U"A[Trigger=x]B[/Trigger]");
    assert(core.OverlapTrigger(11, 1) == static_cast<size_t>(-1));
    return 0;
}
