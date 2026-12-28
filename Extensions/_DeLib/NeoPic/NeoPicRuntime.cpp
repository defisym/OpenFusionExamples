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
    if (renderer.frame.id == token) {
        auto* base = dynamic_cast<const NeoPicPixels*>(picture.Original().get());
        if (base && base->id == token) return base;
    }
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
    if (action == 13) { loadCallback = x != 0; return; }
    if (action == 22) {
        if (!library || library->entries.empty()) return;
        Event event{};
        event.condition = 1;
        const auto weight = library->entries.size();
        event.rows.reserve(weight);
        for (const auto& [name,entry] : library->entries)
            event.rows.emplace_back(name,entry.refCount);
        std::stable_sort(event.rows.begin(),event.rows.end(),[weight](const auto& a,const auto& b) {
            return a.second.GetWeight(weight) > b.second.GetWeight(weight);
        });
        // The Windows loop generates one event even for a non-positive limit.
        event.rows.resize(std::min(weight,std::size_t(std::max(1,int(x)))));
        events.push_back(std::move(event));
        pending = true;
        return;
    }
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
        if (action == 4 && (!library || !library->entries.contains(file))) return;
        auto image = assets.Decode(file,password);
        if (!image) return;
        if (action == 4) {
            // Content URIs and embedded assets may have no filesystem timestamp.
            const auto& before = static_cast<const NeoPicPixels&>(*library->entries.at(file).Base());
            const auto& after = static_cast<const NeoPicPixels&>(*image);
            auto [w,h] = before.GetSize();
            if (before.GetSize() == after.GetSize() &&
                std::equal(before.Data(),before.Data()+w*h,after.Data())) return;
        }
        if (library) library->UpdateLib(file, L"", image);
        else {
            Stop();
            slice.reset();
            picture.SetLocal(image);
            Loaded(file);
            key = password;
        }
        if (loadCallback) {
            Event event{};
            event.condition = 8;
            event.file = file;
            event.original = std::move(image);
            events.push_back(std::move(event));
            pending = true;
        }
        return;
    }
    if (library) {
        if (action == 1 && lib) {
            auto* entry = Source{lib,{},password}.Find(assets,file);
            if (!entry) return;
            if (lib != library && !library->entries.contains(file))
                library->UpdateLib(file,entry->Hash,entry->Base());
            path = file;
            key = password;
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
    case 15: case 24: case 32: {
        if (!Visible()) return;
        Stop();
        slice.reset();
        const auto& src = static_cast<const NeoPicPixels&>(*picture.Original());
        NeoPicTextureHandle output;
        if (action == 15) {
            output = ofe::graphics::Raster::Perspective(src,file,t.hotX,t.hotY);
            if (output) anchor = HotSpotPos::CUSTOM;
        } else if (action == 24) output = ofe::graphics::Raster::StackBlur(src,int(x),float(y),int(z));
        else output = ofe::graphics::Raster::ChangeAlpha(src,int(x),int(y));
        if (output) {
            picture.SetLocal(std::move(output));
            if (action == 32) Loaded(path);
            else Hotspot();
        }
        break;
    }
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

std::uint64_t Object::Frame(int x, int y, int wx, int wy, int rgba, int* info, float* scales, int* nativeFlip) {
    if (nativeFlip) *nativeFlip = 0;
    auto& f = renderer.frame;
    f = {};
    if (!Visible() || !transform.scaleX || !transform.scaleY) return 0;
    if (picture.Changed()) Hotspot();
    if (nativeFlip && (transform.scaleX < 0 || transform.scaleY < 0)) {
        // A draw-only flip keeps the original token, including GPU snapshots.
        picture.Refresh();
        auto image = dynamic_cast<const NeoPicPixels*>(picture.Original().get());
        if (!image) return 0;
        *nativeFlip = (transform.scaleX < 0 ? 1 : 0) | (transform.scaleY < 0 ? 2 : 0);
        f = {image->id, x-wx, y-wy, image->GetSize(), transform};
    } else {
        renderer.Display(picture,x,y,wx,wy,transform);
    }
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

// Raw exports and E11 require actual pixels in the last displayed orientation.
bool Object::NeedsMirror() const {
    const auto& f = renderer.frame;
    if (!f.id || (f.transform.scaleX >= 0 && f.transform.scaleY >= 0)) return false;
    auto* base = dynamic_cast<const NeoPicPixels*>(picture.Original().get());
    return base && base->id == f.id;
}

bool Object::Condition(int op, const std::wstring& name) {
    switch (op) {
    case 1: case 8: return !events.empty() && events.back().condition == op;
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
    case 17: return double(CurrentRef().second.totalRef);
    case 18: return double(CurrentRef().second.priority);
    case 27: return a ? a->GetFrameID() : -1;
    case 28: return a ? a->GetFrameIndex() : -1;
    case 29: return animation.GetSpeed();
    case 30: return a ? a->GetFrameStep() : -1;
    default: return 0;
    }
}

std::wstring Object::Text(int op) const {
    if (op == 16) return CurrentRef().first;
    if (op == 31) {
        for (auto it = events.rbegin(); it != events.rend(); ++it)
            if (it->condition == 8) return it->file;
        return lastFile;
    }
    if (op == 10) return key;
    if (op == 26) return animation.pA ? animation.pA->GetAnimationInfo()->name : L"";
    return op == 33 ? animationPath : path;
}

Object::Event* Object::LoadEvent() {
    for (auto it = events.rbegin(); it != events.rend(); ++it)
        if (it->condition == 8) return &*it;
    return nullptr;
}

const RefCountPair& Object::CurrentRef() const {
    for (auto it = events.rbegin(); it != events.rend(); ++it)
        if (it->condition == 1) return it->rows[it->index];
    return lastRef;
}

int Object::EventStep(bool begin) {
    if (begin) return std::exchange(pending,false) ? events.back().condition : -1;
    if (events.empty()) return -1;
    auto& event = events.back();
    if (event.condition == 1) {
        lastRef = event.rows[event.index];
        if (++event.index < event.rows.size()) return 1;
    } else {
        lastFile = event.file;
        if (event.replacement && event.replacement != event.original) {
            if (library) {
                auto it = library->entries.find(event.file);
                if (it != library->entries.end() && it->second.Base() == event.original)
                    library->UpdateLib(event.file,it->second.Hash,event.replacement);
            } else if (picture.Original() == event.original) {
                picture.SetLocal(event.replacement);
                Hotspot();
            }
        }
    }
    events.pop_back();
    return -1;
}

void Object::Import(NeoPicTextureHandle image, const std::wstring& file) {
    if (!image) return;
    if (library) { library->UpdateLib(file,file,std::move(image)); return; }
    Stop();
    slice.reset();
    picture.SetLocal(std::move(image));
    Loaded(file+L"/LoadFromPointer");
    key.clear();
}

int Object::Coordinate(int op, int coord, bool real, int origin, int extent) {
    std::int64_t value = origin;
    if (real) value += coord;
    else if (op == 12) value += std::int64_t(coord)+extent/2;
    else value += std::int64_t(extent)-coord-int(Number(5))/2;
    return int(std::clamp<std::int64_t>(value,INT32_MIN,INT32_MAX));
}

namespace {
int NextHandle() {
    static std::atomic<std::uint64_t> next{1};
    auto value = next++;
    if (value > INT32_MAX) throw std::overflow_error("NeoPic handle space exhausted");
    return int(value);
}

NeoPicTextureHandle SourceImage(Object& o, Assets& assets, const std::wstring& path,
                               const std::wstring& key) {
    if (!o.library) {
        if (o.NeedsMirror() && !o.renderer.Select(o.picture,o.renderer.frame.transform)) return {};
        return o.picture.Source();
    }
    auto* entry = Source{o.library,{},key}.Find(assets,path);
    return entry ? entry->Base() : nullptr;
}
}

int Application::Publish(NeoPicTextureHandle image, bool retain) {
    if (!image) return 0;
    if (retain) {
        const int handle = NextHandle();
        published.emplace(handle,std::move(image));
        return handle;
    }
    int handle = 0;
    for (auto it = borrowed.begin(); it != borrowed.end();) {
        auto active = it->second.lock();
        if (!active) it = borrowed.erase(it);
        else {
            if (active == image) handle = it->first;
            ++it;
        }
    }
    if (!handle) {
        handle = NextHandle();
        borrowed.emplace(handle,image);
    }
    return handle;
}

int Application::PublishList(std::wstring names) {
    const int handle = NextHandle();
    lists.emplace(handle,std::move(names));
    return handle;
}

void Application::Release(int handle) {
    published.erase(handle);
    lists.erase(handle);
}

Application::Pixels Application::Resolve(int handle) const {
    if (auto it = published.find(handle); it != published.end())
        return std::dynamic_pointer_cast<NeoPicPixels>(it->second);
    if (auto it = borrowed.find(handle); it != borrowed.end())
        return std::dynamic_pointer_cast<NeoPicPixels>(it->second.lock());
    return nullptr;
}

int Application::Handle(Assets& assets, std::int64_t id, int op, const std::wstring& path,
                        const std::wstring& key) {
    auto& o = objects.at(id);
    if (op == 11) return Publish(SourceImage(o,assets,path,key),false);
    auto* e = o.LoadEvent();
    return e ? Publish(e->replacement ? e->replacement : e->original,false) : 0;
}

void Application::Action(Assets& assets, std::int64_t id, int op, std::int64_t peer,
                         const std::wstring& path, double x, double y, double z,
                         const std::wstring& key, const std::wstring& list) {
    auto& o = objects.at(id);
    if (op == 12 || op == 23 || op == 18 || op == 27) {
        if (!std::isfinite(x) || x < 0 || x > INT32_MAX || x != int(x)) return;
        if (op == 12 || op == 23) {
            auto image = Resolve(int(x));
            if (!image) return;
            if (op == 23) o.Import(image,path);
            else if (auto* event = o.LoadEvent()) event->replacement = image;
            return;
        }
        if (x != 0) {
            auto it = lists.find(int(x));
            if (it != lists.end()) o.Change(assets,op == 18 ? 26 : 21,nullptr,path,0,0,0,key,it->second);
            return;
        }
    }
    o.Change(assets,op,peer ? &objects.at(peer) : nullptr,path,x,y,z,key,list);
}

Application::Bitmap Application::Output(Assets& assets, std::int64_t id, int op,
                                        const std::wstring& path, const std::wstring& key,
                                        int width, int height) {
    auto& o = objects.at(id);
    Bitmap result;
    if (op == 11) {
        if (o.Visible() && o.renderer.Select(o.picture,o.transform))
            result.image = o.renderer.Transformed(*o.picture.Source(),o.transform,result.hotX,result.hotY);
    } else {
        result.image = std::dynamic_pointer_cast<NeoPicPixels>(SourceImage(o,assets,path,key));
        if (op == 31 && result.image && result.image->GetSize() != NeoPicTexture::Size{width,height})
            result.image = ofe::graphics::Raster::Resize(*result.image,{width,height});
    }
    return result;
}
}
