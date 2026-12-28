// Standalone model and playback checks. No Fusion or platform headers.
#include "../../_DeLib/NeoPicAnimation.h"
#include "../../_DeLib/NeoPicNineSlice.h"
#include "RendererFixture.h"

#ifdef _WINDOWS_
#error Shared NeoPic headers must not include windows.h
#endif

template<class Model>
static void Reject(const char* text) {
    JsonInterface json;
    CHECK(json.Load(text));
    try {
        Model invalid(json.Get());
    } catch (const std::runtime_error&) {
        return;
    }
    CHECK(false);
}

static void CheckJson() {
    JsonInterface json;
    json.SetComment();
    const std::string bytes = "\xEF\xBB\xBF" R"({ // asset name
        "\u56fe\ud83d\ude80":"\u56fe\ud83d\ude80.png"
    })" "garbage";
    CHECK(json.Load(std::string_view(bytes.data(), bytes.size() - 7)));
    const std::wstring key = L"\u56fe\U0001f680";
    CHECK(JsonInterface::Contains(json.Get(), key));
    std::wstring file;
    CHECK(JsonInterface::GetData(json.Get(), key, file));
    CHECK(file == key + L".png");
    CHECK(to_utf32_string(key) == U"\u56fe\U0001f680");
    CHECK(to_utf8_string(to_utf32_string(key)) == "\xe5\x9b\xbe\xf0\x9f\x9a\x80");
    CHECK(!json.Load(bytes));
    CHECK(json.Get().is_null() && !json.LastError().empty());
    CHECK(json.Load("{}") && json.LastError().empty());
    Reject<Animation>(R"({"frames":[{"file":"x"}]})");
    Reject<Animation>(R"({"info":{"name":"a"},"frames":[]})");
    Reject<Animation>(R"({"info":{"name":"a"},"frames":[{"file":"x","interpolation":{"interval":0}}]})");
    Reject<NineSlice>(R"({"frames":[{"file":"x"}]})");
}

static void CheckAnimation() {
    JsonInterface json;
    CHECK(json.Load(R"({
        "info":{"name":"\u52a8\u753b","speed":100},
        "frames":[
            {"file":"\u56fe\ud83d\ude80.png","angle":40,"alpha":51,
             "hotSpot":{"type":"rb","x":0.5,"y":-2},"scale":{"x":-2,"y":0.5},
             "rgbCoef":{"r":300,"g":128,"b":-1},
             "interpolation":{"interval":2,"type":"EaseIn","func_a":"QUAD"}},
            {"angle":120,"rgbCoef":{"b":20}},
            {"resetExceptFile":true},
            {"reset":true,"file":"end"}
        ]
    })"));
    NeoPicAnimation player;
    auto lookup = [](const std::wstring& file, bool current) {
        CHECK(!current && !file.empty());
        return std::make_shared<Image>(1, 20, 10);
    };
    player.Start(json.Get(), lookup);
    CHECK(player.pA->GetAnimationInfo()->name == L"\u52a8\u753b");
    const auto frame = player.pA->GetCurrentFrame();
    CHECK(frame->file == L"\u56fe\U0001f680.png" && frame->pHotSpot->x == 30.5);
    const auto style = player.Compose(*frame, 200, 0x8040ff, {2, 4});
    CHECK(style.alpha == 160 && style.rgb == 0x802000);
    CHECK(style.angle == 40 && style.scaleX == -4 && style.scaleY == 2);
    CHECK(style.hotX == 30 && style.hotY == 8);
    auto overshoot = *frame;
    overshoot.alpha = 260;
    CHECK(player.Compose(overshoot, 255, 0xffffff, {1, 1}).alpha == 251);
    CHECK(player.pA->GetNextFrame()->pRGBCoef->rgbCoef == 0xff8014);
    auto tick = [&] { CHECK(player.Advance(lookup, [] { CHECK(false); }) == player.pA); };
    player.SetSpeed(50);
    tick();
    CHECK(player.pA->GetFrameID() == 0);
    player.PauseAnimation();
    tick();
    CHECK(player.GetPauseState() && player.pA->GetFrameID() == 0);
    player.ResumeAnimation();
    tick();
    CHECK(player.pA->GetFrameID() == 1);
    player.SetSpeed(100);
    tick();
    CHECK(frame->angle == 60 && frame->pHotSpot->x == 30.5);
    tick();
    CHECK(player.pA->GetFrameIndex() == 1 && frame->angle == 120);
    tick();
    tick();
    CHECK(frame->angle == 0 && frame->pScale->x == 1 && frame->file == L"\u56fe\U0001f680.png");
    tick();
    CHECK(frame->file == L"end");
    tick();
    CHECK(player.pA->GetFrameIndex() == 0);
    player.SetSpeed(-1);
    CHECK(player.GetSpeed() == 0);

    CHECK(json.Load(R"({"info":{"name":"once","updateCur":true,"speed":100,"loop":false},"frames":[{}]})"));
    auto useCurrent = [](const std::wstring& file, bool current) {
        CHECK(current && file.empty());
        return std::make_shared<Image>(2, 12, 14);
    };
    player.SetSpeed(200);
    player.Start(json.Get(), useCurrent);
    CHECK(player.pA->GetCurrentFrame()->pHotSpot->y == 7);
    int finished = 0;
    CHECK(!player.Advance(useCurrent, [&] { ++finished; player.Start(json.Get(), useCurrent); }));
    CHECK(finished == 1 && player.AnimationValid());
    CHECK(!player.Advance(useCurrent, [&] { ++finished; player.ResetPlayback(); }));
    CHECK(finished == 2 && !player.AnimationValid());
}

static void CheckNineSlice() {
    JsonInterface json;
    CHECK(json.Load(R"({"frames":[{"file":"\u56fe"},{"file":"b"},{"file":"c"},
        {"file":"d"},{"file":"e"},{"file":"f"},{"file":"g"},{"file":"h"},{"file":"i"}]})"));
    const NineSlice model(json.Get());
    CHECK(!model.GetNineSliceSettings()->stretch);
    NeoPicLibrary library;
    int index = 0;
    for (const auto& file : model.GetNineSliceFrameData()->files)
        library.UpdateLib(file, L"", std::make_shared<Image>(++index, 2, 2));
    auto references = [&](std::size_t count) {
        for (const auto& item : library.entries) CHECK(item.second.refCount.curRef == count);
    };
    Recorder renderer;
    auto data = json.Get();
    data["settings"]["stretch"] = true;
    {
        NeoPicNineSlice slice(data);
        int lookups = 0;
        bool missing = true, reset = false;
        auto render = [&] {
            return slice.Render(renderer, {32, 20}, {1, 1, 0, 0, 0, false},
                [&](const std::wstring& file) -> SurfaceLibValue* {
                    ++lookups;
                    if (file == L"e" && missing) return nullptr;
                    if (file == L"e" && reset) slice.ResetReference();
                    return &library.entries.at(file);
                });
        };
        CHECK(!render().image && lookups == 5);
        references(0);
        missing = false;
        reset = true;
        CHECK(!render().image && lookups == 10);
        references(0);
        reset = false;
        CHECK(render().image && lookups == 19);
        CHECK(renderer.calls.size() == 9 && renderer.calls[4].stretch && renderer.calls[4].id == 5);
        references(1);
        CHECK(!render().image && renderer.began == 1 && lookups == 19);
        library.UpdateLib(L"e", L"", std::make_shared<Image>(42, 2, 2));
        CHECK(render().image && renderer.calls[4].id == 42 && lookups == 19);
        slice.ResetReference();
        references(0);
        CHECK(render().image && lookups == 28);
        references(1);
    }
    references(0);
}

int main() {
    CheckJson();
    CheckAnimation();
    CheckNineSlice();
    std::puts("NeoPic JSON, animation and nine-slice checks passed.");
}
