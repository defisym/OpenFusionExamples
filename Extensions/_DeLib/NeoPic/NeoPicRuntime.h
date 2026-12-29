#pragma once

#include "NeoPicRaster.h"
#include "NeoPicAnimation.h"
#include "NeoPicNineSlice.h"

#include "NeoPicAssets.h"

namespace neopic {
struct Source {
    NeoPicLibrary* library = nullptr;
    std::wstring prefix, key;
    SurfaceLibValue* Find(Assets& assets, const std::wstring& file) const {
        if (!library) return nullptr;
        auto path = prefix + file;
        std::replace(path.begin(), path.end(), L'\\', L'/');
        auto it = library->entries.find(path);
        if (it != library->entries.end()) return &it->second;
        auto image = assets.Decode(path,key);
        return image ? &library->UpdateLib(path, L"", std::move(image)) : nullptr;
    }
};

struct Object {
    using Transform = NeoPicRenderer::Transform;
    Library* library = nullptr;
    Object() = default;
    ~Object() { if (library) library->Detach(this); }
    void Bind(Library& lib) {
        lib.Attach(this);
        library = &lib;
    }
    NeoPicRaster renderer;
    NeoPicPicture picture;
    Transform transform{1,1,0,0,0,false}, original{};
    HotSpotPos anchor = HotSpotPos::MM, originalAnchor = HotSpotPos::MM;
    bool keepAngle = false;
    std::wstring path, key, animationPath;
    Source frames, tiles;
    NeoPicAnimation animation;
    std::unique_ptr<NeoPicNineSlice> slice;

    // Action 25 pins the original texture independently of the display slot.
    // The adapter maps a Fusion parameter name to its index in the current effect.
    struct EffectImage { std::shared_ptr<const NeoPicPixels> pixels; };
    std::map<int, std::shared_ptr<EffectImage>> effectImages;
    const NeoPicPixels* SetEffectImage(Assets& assets, Object* other, int parameter,
                                       const std::wstring& file, const std::wstring& password);
    void ClearEffectImage(int parameter) {
        if (parameter < 0) effectImages.clear();
        else effectImages.erase(parameter);
    }
    const NeoPicPixels* Pixels(std::uint64_t token) const;

    // Fusion dispatches synchronously outside the bridge. Stack frames isolate
    // nested actions and snapshots survive mutation of the Lib during C1.
    struct Event {
        int condition;
        std::wstring file;
        NeoPicTextureHandle original, replacement;
        RefCountVec rows;
        std::size_t index = 0;
    };
    bool loadCallback = false, pending = false;
    std::vector<Event> events;
    std::wstring lastFile;
    RefCountPair lastRef;
    int EventStep(bool begin);
    Event* LoadEvent();
    const RefCountPair& CurrentRef() const;
    void Import(NeoPicTextureHandle image, const std::wstring& file);
    int Coordinate(int op, int coord, bool real, int origin, int extent);
    bool Visible() const { return !library && picture.Source() && picture.Source()->IsValid(); }
    void Hotspot() {
        if (!Visible()) return;
        auto [w,h] = picture.Source()->GetSize();
        UpdateHotSpot(anchor,w,h,transform.hotX,transform.hotY);
    }
    void Loaded(std::wstring name) {
        renderer.frame = {};
        path = std::move(name);
        transform.scaleX = transform.scaleY = 1;
        if (!keepAngle) transform.angle = 0;
        transform.hotX = transform.hotY = 0;
        Hotspot();
    }
    void Stop() {
        if (animation.pA && animation.pA->GetAnimationInfo()->restore) {
            original.resample = transform.resample;
            transform = original;
            anchor = originalAnchor;
        }
        animation.ResetPlayback();
        animationPath.clear();
    }
    auto Lookup(Assets& assets) {
        return [this,&assets](const std::wstring& name, bool current) -> NeoPicTextureHandle {
            if (current) return picture.Original();
            const auto entry = frames.Find(assets, name);
            return entry ? entry->Base() : nullptr;
        };
    }
    void RenderSlice(Assets& assets) {
        if (!Visible() || !slice || !tiles.library) return;
        auto result = slice->Render(renderer, transform.Scaled(picture.Source()->GetSize()), transform,
            [&](const std::wstring& file) { return tiles.Find(assets, file); });
        if (!result.image) return;
        picture.SetLocal(std::move(result.image));
        transform.scaleX = result.scaleX;
        transform.scaleY = result.scaleY;
        Hotspot();
    }
    int Tick(Assets& assets) {
        if (library) return library->Tick(this,assets);
        int events = 0;
        if (picture.Changed()) { picture.Refresh(); Hotspot(); }
        if (animation.AnimationValid() && (frames.library || animation.pA->GetAnimationInfo()->updateCur)) {
            const auto active = animation.Advance(Lookup(assets), [&] { ++events; });
            if (active) {
                const auto& f = *active->GetCurrentFrame();
                if (!active->GetAnimationInfo()->updateCur) {
                    auto* entry = frames.Find(assets, f.file);
                    if (entry && picture.Entry() != entry) {
                        picture.Attach(*entry);
                        path = frames.prefix + f.file;
                        key = frames.key;
                    }
                }
                auto style = Style(0xffffffff);
                transform = {style.scaleX,style.scaleY,style.angle,style.hotX,style.hotY,transform.resample};
                anchor = HotSpotPos::CUSTOM;
            }
        }
        RenderSlice(assets);
        return events;
    }
    NeoPicAnimation::Style Style(std::uint32_t rgba) const {
        return NeoPicAnimation::Compose(*animation.pA->GetCurrentFrame(), rgba >> 24, rgba & 0xffffff,
                                         {original.scaleX,original.scaleY});
    }
    // Shared frame layout for the platform bridges. Geometry includes the
    // unscaled image, transformed bounds, filtering and composed color.
    std::uint64_t Frame(int x, int y, int wx, int wy, int rgba, int* info, float* scales,
                        int* nativeFlip = nullptr);
    bool NeedsMirror() const;
    bool Condition(int op, const std::wstring& name);
    double Number(int op);
    std::wstring Text(int op) const;
    void Change(Assets& assets, int action, Object* other, const std::wstring& file,
                double x, double y, double z, const std::wstring& password = {},
                const std::wstring& list = {});
};

struct Application {
    // Destroy displays and tile leases before the libraries they reference.
    NeoPicLibraryRegistry<Library> libraries;
    std::map<std::int64_t,Object> objects;
    // Fusion expression integers cannot carry a pointer on 64-bit targets.
    // Borrowed handles follow the texture, explicit external publications
    // belong to the producer until release. IDs are never native addresses.
    using Pixels = std::shared_ptr<NeoPicPixels>;
    struct Bitmap { Pixels image; int hotX = 0, hotY = 0; };
    std::map<int,std::weak_ptr<NeoPicTexture>> borrowed;
    std::map<int,NeoPicTextureHandle> published;
    std::map<int,std::wstring> lists;
    int Publish(NeoPicTextureHandle image, bool retain);
    int PublishList(std::wstring names);
    void Release(int handle);
    void Action(Assets& assets, std::int64_t id, int op, std::int64_t peer,
                const std::wstring& path, double x, double y, double z,
                const std::wstring& key, const std::wstring& list);
    int Handle(Assets& assets, std::int64_t id, int op, const std::wstring& path, const std::wstring& key);
    Bitmap Output(Assets& assets, std::int64_t id, int op, const std::wstring& path,
                  const std::wstring& key, int width, int height);
    Pixels Resolve(int handle) const;
    double Number(std::int64_t id, int op) { return objects.at(id).Number(op); }
};
}
