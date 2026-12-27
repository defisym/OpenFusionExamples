#include "NeoPicRuntime.h"

namespace neopic {
const NeoPicPixels* Object::SetEffectImage(Assets& assets, Object* other, int parameter,
                                           const std::wstring& file, const std::wstring& password) {
    if (library || !other || !other->library || parameter < 0) return nullptr;
    auto* entry = Source{other->library,{},password}.Find(assets,file);
    if (!entry) return nullptr;
    auto pixels = std::dynamic_pointer_cast<const NeoPicPixels>(entry->Base());
    if (!pixels || !pixels->IsValid()) return nullptr;

    // A weak reference to the binding (not to the pixels) expires even if
    // another display or library still owns this exact image.
    auto binding = std::make_shared<EffectImage>(EffectImage{pixels});
    entry->UpdateShaderUsage();
    entry->RefShader([weak = std::weak_ptr<EffectImage>(binding)](const NeoPicTexture& image) {
        auto active = weak.lock();
        return active && active->pixels.get() == &image;
    });
    effectImages.insert_or_assign(parameter,std::move(binding));
    return pixels.get();
}

const NeoPicPixels* Object::Pixels(std::uint64_t token) const {
    auto* source = dynamic_cast<const NeoPicPixels*>(picture.Source().get());
    if (source && source->id == token) return source;
    for (const auto& pair : effectImages)
        if (pair.second->pixels->id == token) return pair.second->pixels.get();
    return nullptr;
}

void Object::Change(Assets& assets, int action, Object* other, const std::wstring& file,
                    double x, double y, double z, const std::wstring& password,
                    const std::wstring& list) {
    for (auto value : {x,y,z})
        if (!std::isfinite(value) || value < INT32_MIN || value > INT32_MAX)
            throw std::invalid_argument("Invalid NeoPic parameter");
    auto& t = transform;
    auto* lib = other ? other->library : nullptr;
    if (library && (action == 19 || action == 26 || (action == 18 && x == 0))) {
        library->Start(this,assets,file,password,list,action == 26);
        return;
    }
    if (library && action == 20) { library->Clean(assets,true,int(x)); return; }
    if (library && (action == 21 || (action == 27 && x == 0))) {
        library->Keep(assets,file,list);
        return;
    }
    if (action == 2) { if (library) library->ResetLib(); return; }
    if (action == 3) { if (library) library->EraseUnused(file); return; }
    if (action == 0 || action == 4) {
        if (action == 4 && !library) return;
        auto image = assets.Decode(file,password);
        if (!image) return;
        if (library) library->UpdateLib(file, L"", std::move(image));
        else {
            Stop();
            slice.reset();
            picture.SetLocal(std::move(image));
            Loaded(file);
            key = password;
        }
        return;
    }
    if (library) {
        if (action == 1 && lib && lib != library && !library->entries.contains(file)) {
            auto* entry = Source{lib,{},password}.Find(assets,file);
            // Pixels are immutable. The destination owns its slot and variants.
            if (entry) library->UpdateLib(file, L"", entry->Base());
        }
        return;
    }
    switch (action) {
    case 1: {
        auto* entry = Source{lib,{},password}.Find(assets,file);
        if (!entry) return;
        Stop();
        slice.reset();
        picture.Attach(*entry);
        Loaded(file);
        key = password;
        break;
    }
    case 5:
        Stop();
        anchor = static_cast<HotSpotPos>(int(x));
        t.hotX = int(y); t.hotY = int(z);
        Hotspot();
        break;
    case 6: case 7: case 10: {
        Stop();
        if (!Visible()) return;
        if (action == 7) { t.angle = float(std::fmod(x,360.0)); break; }
        const auto size = picture.Source()->GetSize();
        if (action == 10) { x /= size.width; y /= size.height; }
        if (std::abs(x)*size.width > 10000000 || std::abs(y)*size.height > 10000000) return;
        t.scaleX = float(x); t.scaleY = float(y);
        break;
    }
    case 8:
        if (lib && Visible() && !picture.Entry()) { picture.Publish(*lib,file); path = file; }
        break;
    case 9:
        if (picture.Entry()) picture.SetLocal(picture.Entry()->Base());
        break;
    case 14: t.resample = x != 0; break;
    case 16: case 28: {
        if (!Visible() || (action == 16 && x == 0 && y == 0)) return;
        Stop();
        slice.reset();
        // Edit the original pixels. A display may still have the previous
        // frame's flip selected when several actions run before the next draw.
        auto image = action == 16 ? renderer.OffsetImage(*picture.Original(),int(x),int(y),z != 0)
                                  : renderer.Mosaic(*picture.Original(),{int(x),int(y)});
        if (image) { picture.SetLocal(std::move(image)); Hotspot(); }
        break;
    }
    case 17:
        if (other && other != this && other->Visible()) {
            Stop();
            slice.reset();
            if (other->picture.Entry()) picture.Attach(*other->picture.Entry());
            else picture.SetLocal(other->picture.Original());
            Loaded(other->path);
            key = other->key;
            if (x) { t = other->transform; anchor = other->anchor; }
        }
        break;
    case 33: case 42: {
        auto& source = action == 33 ? frames : tiles;
        if (action == 42 && slice) slice->ResetReference();
        source = {lib,file,password};
        if (!file.empty() && file.back() != L'/') source.prefix += L'/';
        break;
    }
    case 34: case 43: {
        JsonInterface json;
        json.SetComment();
        auto bytes = assets.Read(file,password);
        if (!json.Load(std::string_view(bytes))) throw std::runtime_error(json.LastError());
        Stop();
        if (action == 34) {
            original = t;
            originalAnchor = anchor;
            animation.Start(json.Get(),Lookup(assets));
            animationPath = file;
            slice.reset();
        } else {
            slice = std::make_unique<NeoPicNineSlice>(json.Get());
            picture.SetLocal(std::make_shared<NeoPicPixels>(NeoPicTexture::Size{4,4}));
        }
        break;
    }
    case 35: Stop(); break;
    case 36: animation.SetSpeed(int(x)); break;
    case 37: animation.PauseAnimation(); break;
    case 38: animation.ResumeAnimation(); break;
    case 39: if (animation.pA) animation.pA->SetFrameID(int(x)); break;
    case 40: if (animation.pA) animation.pA->SetFrameIndex(int(x)); break;
    case 41: if (animation.pA) animation.pA->SetFrameStep(x); break;
    case 44: slice.reset(); break;
    case 45: RenderSlice(assets); break;
    }
}

std::uint64_t Object::Frame(int x, int y, int wx, int wy, int rgba, int* info, float* scales) {
    auto& f = renderer.frame;
    f = {};
    if (!Visible() || !transform.scaleX || !transform.scaleY) return 0;
    if (picture.Changed()) Hotspot();
    renderer.Display(picture,x,y,wx,wy,transform);
    if (!f.id) return 0;
    auto& t = f.transform;
    auto scaled = t.Scaled(f.size);
    int hx = t.hotX, hy = t.hotY;
    UpdateHotSpot(anchor,scaled.width,scaled.height,hx,hy);
    auto bounds = NeoPicRaster::Bounds(scaled,t.angle,hx,hy);
    if (animation.pA) {
        auto style = Style(rgba);
        rgba = int((std::uint32_t(style.alpha)<<24) | style.rgb);
    }
    const int geometry[] = {f.x,f.y,f.size.width,f.size.height,t.hotX,t.hotY,
                   bounds.width,bounds.height,hx,hy,t.resample,animation.pA != nullptr,rgba};
    const float values[] = {std::abs(t.scaleX),std::abs(t.scaleY),t.angle};
    std::copy_n(geometry,std::size(geometry),info);
    std::copy_n(values,std::size(values),scales);
    return f.id;
}

bool Object::Condition(int op, const std::wstring& name) {
    switch (op) {
    case 2: return Visible();
    case 3: return !Visible() || picture.IsTransparent();
    case 4: return library && library->entries.contains(name);
    case 6: return animation.AnimationValid();
    case 7: return animation.GetPauseState();
    case 9: return !animation.pA || animation.pA->AnimationFinished();
    default: return false;
    }
}

double Object::Number(int op) {
    auto& t = transform;
    auto a = animation.pA;
    if (op <= 8 && !Visible()) return -1;
    switch(op) {
    case 0: return t.hotX;
    case 1: return t.hotY;
    case 2: return picture.Source()->GetSize().width;
    case 3: return picture.Source()->GetSize().height;
    case 4: return t.Scaled(picture.Source()->GetSize()).width;
    case 5: return t.Scaled(picture.Source()->GetSize()).height;
    case 6: return t.scaleX;
    case 7: return t.scaleY;
    case 8: return t.angle;
    case 27: return a ? a->GetFrameID() : -1;
    case 28: return a ? a->GetFrameIndex() : -1;
    case 29: return animation.GetSpeed();
    case 30: return a ? a->GetFrameStep() : -1;
    default: return 0;
    }
}

std::wstring Object::Text(int op) const {
    if (op == 10) return key;
    if (op == 26) return animation.pA ? animation.pA->GetAnimationInfo()->name : L"";
    return op == 33 ? animationPath : path;
}
}
