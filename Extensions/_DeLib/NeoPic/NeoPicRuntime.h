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

    bool Visible() const { return !library && picture.Source() && picture.Source()->IsValid(); }
    void Hotspot() {
        if (!Visible()) return;
        auto [w,h] = picture.Source()->GetSize();
        UpdateHotSpot(anchor,w,h,transform.hotX,transform.hotY);
    }
    void Loaded(std::wstring name) {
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
    std::uint64_t Frame(int x, int y, int wx, int wy, int rgba, int* info, float* scales);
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
    double Number(std::int64_t id, int op) {
        return op == 21 ? double(libraries.GetEstimateMemUsage().estimateRAMSizeMB) : objects.at(id).Number(op);
    }
};
}
