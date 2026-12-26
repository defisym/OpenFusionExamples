// Build as a standalone C++20 program. No Fusion or platform headers.
#include "RendererFixture.h"

static void CheckCache() {
    NeoPicLibrary library;
    Recorder renderer;
    NeoPicPicture a, b;
    auto original = std::make_shared<Image>(0, 30, 40);
    a.SetLocal(original);
    auto draw = [&](NeoPicPicture& picture, float sx, float sy) {
        renderer.Display(picture, 0, 0, 0, 0, {sx, sy, 0, 0, 0, false});
    };
    draw(a, 1, -1);
    CHECK(renderer.mirrors == 1 && renderer.drawn == 2);
    auto vertical = a.Source();
    a.Publish(library, L"hero");
    auto& entry = library.entries.at(L"hero");
    b.Attach(entry);
    CHECK(entry.refCount.curRef == 2 && entry.refCount.totalRef == 2);
    CHECK(a.IsTransparent() && b.IsTransparent() && original->queries == 1);
    draw(b, 1, -1);
    CHECK(b.Source() == vertical && a.Source() == original && renderer.mirrors == 1);
    draw(a, -1, -1);
    CHECK(renderer.mirrors == 2 && renderer.drawn == 3 && b.Source() == vertical);
    draw(b, -1, -1);
    CHECK(a.Source() == b.Source() && renderer.mirrors == 2);
    renderer.failMirror = true;
    draw(b, -1, 1);
    CHECK(b.Source() == a.Source() && library.GetEstimateMemUsage().estimateRAMSizeMB == 9);
    renderer.failMirror = false;
    draw(b, -1, 1);
    CHECK(renderer.drawn == 1 && renderer.mirrors == 4);
    CHECK(library.GetEstimateMemUsage().estimateRAMSizeMB == 12);
    library.ResetLib();
    CHECK(library.entries.size() == 1);

    // Reload while two displays and a shader still use the old resource.
    bool bound = true;
    entry.RefShader([&](const NeoPicTexture& texture) { return bound && &texture == original.get(); });
    auto replacement = std::make_shared<Image>(100, 30, 40);
    library.UpdateLib(L"hero", L"v2", replacement);
    CHECK(a.Changed() && b.Changed() && a.Source() == replacement && b.Source() == replacement);
    CHECK(!b.IsTransparent() && entry.refCount.curRef == 2);
    library.ResetLib();
    CHECK(library.entries.size() == 2 && library.GetEstimateMemUsage().estimateRAMSizeMB == 12);
    bound = false;
    library.ResetLib();
    CHECK(library.entries.size() == 1 && library.GetEstimateMemUsage().estimateRAMSizeMB == 0);
    draw(a, -1, -1);
    CHECK(renderer.drawn == 103 && renderer.mirrors == 6);
    CHECK(library.GetEstimateMemUsage().estimateVRAMSizeMB == 15);
    b.SetLocal(vertical);
    CHECK(entry.refCount.curRef == 1 && !b.Entry());
    library.EraseUnused(L"hero");
    CHECK(library.entries.size() == 1);
    library.UpdateLib(L"hero", L"v3", std::make_shared<Image>(8, 2, 2));
    CHECK(library.GetEstimateMemUsage().estimateVRAMSizeMB == 0 && b.Source() == vertical);

    // A preload must never replace an image loaded while it was in flight.
    NeoPicPreload staged;
    staged[L"hero"] = {L"stale", std::make_shared<Image>(4, 4, 4)};
    std::weak_ptr<NeoPicTexture> stale = staged.at(L"hero").second;
    staged[L"icon"] = {L"new", std::make_shared<Image>(6, 4, 4)};
    library.Merge(staged);
    CHECK(staged.empty() && stale.expired() && entry.Hash == L"v3");
    CHECK(library.GetEstimateMemUsage().estimateRAMSizeMB == 6);
    library.gc.AppendKeepList({L"icon"});
    library.gc.UpdateCleanVec();
    CHECK(!library.gc.AbleToClean());
    a.SetLocal({});
    library.gc.ClearKeepList();
    library.gc.UpdateCleanVec();
    CHECK(library.gc.GetCleanItem().first == L"icon");
    CHECK(library.gc.GetCleanItem().first == L"hero");
    library.ResetLib();
    CHECK(library.entries.empty() && library.GetEstimateMemUsage().estimateRAMSizeMB == 0);
    std::puts("PASS NeoPic texture sharing, flips, reload, shader pinning, staging, accounting and GC");
}

static void CheckNamedLibraries() {
    NeoPicLibraryRegistry<> app, anotherApp;
    std::wstring name = L"UI";
    auto& first = app.GetOrCreate(name);
    name = L"World";
    auto& other = app.GetOrCreate(name);
    auto& peer = app.GetOrCreate(L"UI");
    CHECK(&first == &peer && &first != &other);
    CHECK(&app.GetOrCreate(L"ui") != &first);
    CHECK(&app.GetOrCreate(L"UI ") != &first);
    CHECK(&app.GetOrCreate(L"") == &app.GetOrCreate(L""));
    CHECK(&app.GetOrCreate(L"\u56fe\u5e93") == &app.GetOrCreate(L"\u56fe\u5e93"));
    CHECK(anotherApp.GetOrCreate(L"UI").entries.empty());

    NeoPicPicture picture;
    picture.SetLocal(std::make_shared<Image>(0, 20, 10));
    picture.Publish(first, L"hero");
    auto& slot = peer.entries.at(L"hero");
    CHECK(picture.Entry() == &slot && peer.Owns(&slot) && !other.Owns(&slot));
    other.UpdateLib(L"hero", L"B", std::make_shared<Image>(100, 2, 2));
    CHECK(app.GetEstimateMemUsage().estimateRAMSizeMB == 3);
    CHECK(app.GetEstimateMemUsage().estimateVRAMSizeMB == 5);
    CHECK(other.entries.at(L"hero").refCount.curRef == 0);
    CHECK(peer.entries.at(L"hero").refCount.curRef == 1);
    peer.UpdateLib(L"hero", L"A2", std::make_shared<Image>(2, 5, 5));
    CHECK(picture.Changed() && picture.Source()->GetSize() == NeoPicTexture::Size{5, 5});
    CHECK(other.entries.at(L"hero").Base()->GetSize() == NeoPicTexture::Size{2, 2});
    picture.SetLocal({});
    peer.gc.AppendKeepList({L"hero"});
    first.gc.UpdateCleanVec();
    other.gc.UpdateCleanVec();
    CHECK(!first.gc.AbleToClean() && other.gc.AbleToClean());
    other.ResetLib();
    CHECK(other.entries.empty() && app.GetOrCreate(L"UI").entries.at(L"hero").Hash == L"A2");
    CHECK(app.GetEstimateMemUsage().estimateVRAMSizeMB == 0);
    CHECK(anotherApp.GetOrCreate(L"UI").entries.empty());
    std::puts("PASS NeoPic named libraries, exact keys, per-library reference counts, GC and app isolation");
}

int main() {
    CheckNamedLibraries();
    CheckCache();
    using Size = Recorder::Size;
    Recorder backend;
    NeoPicRenderer& renderer = backend;
    const Recorder::Transform pose{-1.25f, 1.5f, -17.5f, 6, -4, true};
    NeoPicPicture picture;
    picture.SetLocal(std::make_shared<Image>(0, 17, 21));
    renderer.Display(picture, 10, 35, 21, 2, pose);
    CHECK(backend.screenX == -11 && backend.screenY == 33);
    CHECK(backend.last.hotX == 6 && backend.last.hotY == -4 && backend.last.resample);
    CHECK(backend.last.scaleX == -1.25f && backend.last.scaleY == 1.5f && backend.last.angle == -17.5f);
    CHECK(pose.Scaled({17, 21}) == Size{21, 31});

    Recorder::Tiles tiles{};
    for (int i = 0; i < 9; ++i) {
        tiles[i] = std::make_shared<Image>(i, 40, 55);
    }
    auto render = [&](int w, int h, bool stretch = false, bool reload = false) {
        return renderer.RenderNineSlice(tiles, {w, h}, stretch, reload, pose);
    };

    // Below minimum: four corners, no center or edges.
    auto first = render(40, 55);
    CHECK(first.image && first.scaleX == 0.5f && first.scaleY == 0.5f);
    CHECK(backend.target == Size{80, 110} && backend.calls.size() == 4);
    CHECK(backend.calls[0].id == 0 && backend.calls[1].id == 2 &&
          backend.calls[2].id == 6 && backend.calls[3].id == 8);
    CHECK(!render(80, 110).image && backend.began == 1);

    // Two full repeats and a clipped repeat on both axes.
    auto tiled = render(171, 227);
    CHECK(tiled.image && tiled.scaleX == -1 && tiled.scaleY == 1);
    CHECK(backend.calls.size() == 25 && backend.began == 2);
    const int startsX[] = {0, 40, 80, 120, 131, 171};
    const int startsY[] = {0, 55, 110, 165, 172, 227};
    const int indices[] = {0, 1, 1, 1, 2};
    for (int row = 0; row < 5; ++row) {
        for (int col = 0; col < 5; ++col) {
            const auto& call = backend.calls[row * 5 + col];
            CHECK(!call.stretch && call.id == indices[row] * 3 + indices[col]);
            CHECK(call.area.x == startsX[col] && call.area.y == startsY[row]);
            CHECK(call.area.width == startsX[col + 1] - startsX[col]);
            CHECK(call.area.height == startsY[row + 1] - startsY[row]);
        }
    }
    CHECK(render(171, 227, true).image != nullptr);
    CHECK(backend.calls.size() == 9 && backend.calls[4].stretch);
    CHECK(backend.calls[4].area.width == 91 && backend.calls[4].area.height == 117);
    CHECK(!render(171, 227, true).image);
    CHECK(render(171, 227, true, true).image != nullptr);
    CHECK(first.image->GetSize() == Size{80, 110} && static_cast<Image&>(*first.image).id == 1);
    tiles[4] = std::make_shared<Image>(42, 40, 55);
    CHECK(render(171, 227, true).image && backend.calls[4].id == 42);

    // The adapter must be able to retry without publishing partial output.
    const int completed = backend.snapshots;
    backend.failBegin = true;
    CHECK(!render(150, 180).image);
    backend.failBegin = false;
    backend.failDraw = true;
    CHECK(!render(150, 180).image && backend.began == backend.ended);
    backend.failDraw = false;
    backend.failCopy = true;
    CHECK(!render(150, 180).image && backend.snapshots == completed);
    backend.failCopy = false;
    CHECK(render(150, 180).image != nullptr && backend.snapshots == completed + 1);
    tiles[4] = std::make_shared<Image>(4, 0, 55);
    CHECK(!render(150, 180, false, true).image);
    tiles[4] = nullptr;
    CHECK(!render(150, 180).image);
    std::puts("PASS NeoPic display, nine-slice geometry, cache, ownership and retry");
}
