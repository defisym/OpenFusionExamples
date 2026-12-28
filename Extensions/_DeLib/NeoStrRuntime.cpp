#include "NeoStrRuntime.h"
#include "NeoStrCore.h"
#include "NeoStrRendererOpenType.h"
#include "NeoStrGLES3.h"
#include "NeoStrString.h"
#include "FormatByVector.h"
#include "HotSpot.h"
#include "UnicodeConversion.h"
#include "Encryption/CAPI.h"
#include <bit>
#include <cstring>
#include <map>
#include <optional>

namespace {
using Text = std::u16string;
using Blob = std::shared_ptr<hb_blob_t>;

Text copy(NeoStrString16 s) {
    Text text(s.size, 0);
    if (s.size) std::memcpy(text.data(), s.data, s.size * sizeof(char16_t));
    return text;
}

void result(const NeoStrHost* host, const Text& text) {
    if (host && host->string)
        host->string(host->context, {reinterpret_cast<const uint16_t*>(text.data()), uint32_t(text.size())});
}

struct Link {
    int fixed = 0;
    bool callback = false;
    Text name;
};

struct Resources {
    std::vector<Blob> fonts;
    std::vector<std::string> paths;
    Link link;
    unsigned icons = 0;
    std::map<int, int> images;
};

struct Icon { int id, x, y, size; bool smooth; };

// The SDK writes Win32 EDITDATA, including its padding, even on 64-bit targets.
struct Properties {
    const uint8_t* bytes;
    int32_t number(int offset) const {
        int32_t v;
        std::memcpy(&v, bytes + offset, 4);
        return v;
    }
    int word(int offset) const { return bytes[offset] | bytes[offset+1] << 8; }
    float real(int offset) const { return std::bit_cast<float>(number(offset)); }
    Text family() const {
        Text s;
        for (int i = 40; i < 104 && word(i); i += 2) s.push_back(char16_t(word(i)));
        return s;
    }
};

int integer(double value) {
    return value >= INT32_MIN && value <= INT32_MAX ? int(value) : 0;
}

struct Runtime final : NeoStrFrameSink<NeoStrHarfBuzzBatch>, NeoStrAdapter {
    std::shared_ptr<Resources> app;
    const NeoStrHost* host = nullptr;
    bool alive = true, busy = false, dirty = true, pending = false, ready = false;
    bool global, forceIcons, clip, vertical, objectClip, scroll = false, tabEM;
    bool managed = true, smooth;
    int row, col, align, borderX, borderY, tab;
    uint16_t tick = 0;
    unsigned flags, seenIcons = 0;
    size_t seenFonts = 0, tagIndex = 0;
    float iconX, iconY, iconScale, remarkX, remarkY, scrollX = 0, scrollY = 0;
    int offsetX = 0, offsetY = 0, width = 0, height = 0, originX = 0, originY = 0;
    int lastX = 0, lastY = 0, screenW = 65535, screenH = 65535;
    HotSpotPos hotspot;
    NeoStrView view{};
    Text raw, family, tagName, triggerName, triggerContent;
    std::optional<FormatByVector<std::wstring>> format;
    UnicodeIndexMap rawMap, textMap;
    Link link;
    const ControlParams* iconParams = nullptr;
    const std::vector<std::u32string>* tagParams = nullptr;
    int iconResult = -1;
    std::vector<Icon> icons;
    WordBreakHandler words;
    NeoStrFormatDefinitions definitions;
    NeoStrCore::RenderOptions options;
    CharPos last{};
    NeoStrGLES3 gl;
    NeoStrRendererOpenType renderer{*this};
    std::unique_ptr<NeoStrCore> core;
    std::optional<NeoStrHarfBuzzBatch> frame;

    Runtime(std::shared_ptr<Resources> resources, Properties p, Text text) : app(std::move(resources)) {
        const auto b = p.bytes;
        raw = std::move(text);
        view.width = p.word(0);
        view.height = p.word(2);
        view.rgb = (b[4] << 16) | (b[5] << 8) | b[6];
        align = p.number(8);
        view.fontHeight = p.number(12);
        view.weight = p.number(28);
        view.decoration = !!b[32] | (!!b[33] << 1) | (!!b[34] << 2);
        family = p.family();
        row = p.number(120); col = p.number(124);
        clip = b[131]; borderX = p.word(132); borderY = p.word(134);
        vertical = b[136];
        hotspot = HotSpotPos(p.number(140));
        view.hotX = p.number(144); view.hotY = p.number(148);
        view.sx = view.sy = 1;
        iconX = p.real(152); iconY = p.real(156); iconScale = p.real(160);
        smooth = b[164]; flags = unsigned(p.number(168));
        global = b[172]; forceIcons = b[173]; tab = b[174]; tabEM = b[175];
        remarkX = p.real(176); remarkY = p.real(180); objectClip = b[184];
        updateHotspot();
        options.UpdateTagCallback([this](const auto& name, const auto& params) {
            tagName = to_utf16_string(name);
            tagParams = &params;
            event(1);
            event(2);
            tagParams = nullptr;
        });
    }

    void updateHotspot() {
        UpdateHotSpot(hotspot, view.width, view.height, view.hotX, view.hotY);
    }

    void event(int id) {
        if (alive && host && host->event) host->event(host->context, id);
    }

    uint32_t ResolveIcon(ControlParams& params) override {
        const Link source = global ? app->link : link;
        if (!alive || !source.fixed || !host || iconParams) return uint32_t(-1);
        if (!source.callback) {
            if (!host->active) return uint32_t(-1);
            auto at = [&](size_t i) {
                if (i >= params.size()) return 0;
                const auto value = to_utf8_string(params[i]);
                return integer(std::strtol(value.c_str(), nullptr, 10));
            };
            return host->active(host->context, source.fixed, at(0), at(1), at(2));
        }
        iconResult = -1;
        iconParams = &params;
        event(0);
        iconParams = nullptr;
        return iconResult;
    }
    void DrawIcon(uint32_t id, int x, int y, int size, bool resample) override {
        if (id != uint32_t(-1) && size > 0) icons.push_back({int(id), x, y, size, resample});
    }
    void Finish() override {}

    bool Submit(NeoStrHarfBuzzBatch& batch) override {
        // A layout expression can run before a GL context exists. Keep just
        // this pending submission until Fusion enters its display callback.
        width = batch.width;
        height = batch.height;
        frame.emplace(std::move(batch));
        pending = true;
        return true;
    }

    NeoStrFontStyle style() const {
        return {to_utf32_string(family), view.fontHeight, view.weight,
            bool(view.decoration & 1), bool(view.decoration & 2), bool(view.decoration & 4)};
    }

    void layout() {
        if (busy || !alive || iconParams) return;
        if (global && forceIcons && seenIcons != app->icons) { seenIcons = app->icons; dirty = true; }
        while (seenFonts < app->fonts.size()) {
            renderer.AddFonts(app->fonts[seenFonts++].get());
            dirty = true;
        }
        if (!dirty) return;
        busy = true;
        struct Guard { bool& busy; ~Guard() { busy = false; } } guard{busy};
        dirty = pending = ready = false;
        icons.clear();
        frame.reset();
        triggerName.clear(); triggerContent.clear();
        core = std::make_unique<NeoStrCore>(renderer, *this, words, style(),
            0xff000000u | view.rgb, align, &definitions);
        core->SetAlign(align, vertical);
        core->SetSpace(row, col);
        core->SetTabProperties(tab, tabEM);
        core->SetBorderOffset(borderX, borderY);
        core->SetRemarkOffset(remarkX, remarkY);
        core->SetIConOffset(iconX, iconY);
        core->SetIConScale(iconScale);
        core->SetIConResample(smooth);
        core->SetShakeTimer(tick);
        const auto source = to_utf32_string(raw, &rawMap);
        const auto end = raw.size();
        const NeoStrRect rect{lastX, lastY, lastX + view.width, lastY + view.height};
        core->GetFormat(source, flags, true);
        to_utf16_string(core->GetText(), &textMap);
        last = core->CalculateRange(&rect);
        auto render = options;
        render.SetClip(!scroll && clip, screenW, screenH);
        render.SetClipToObject(!scroll && objectClip);
        render.tagCallbackPoint = rawMap.codePointAt(tagIndex);
        if (!alive || !core->RenderPerChar(&rect, render)) return;
        if (managed && !dirty) tagIndex = end ? end - 1 : 0;
        originX = -borderX;
        originY = int(core->StartY()) - borderY;
        offsetX = offsetY = 0;
        if (scroll) {
            const int dx = integer(std::clamp(width * scrollX, -1.e8f, 1.e8f)) + borderX;
            const int dy = integer(std::clamp(height * scrollY, -1.e8f, 1.e8f)) + borderY;
            offsetX = dx - borderX;
            offsetY = dy - borderY + int(core->StartY());
            originX = -dx;
            originY = -dy;
            // Crop on the GPU, before Fusion rotates/scales the texture.
            for (auto& v : frame->vertices) { v.x -= dx; v.y -= dy; }
            frame->width = view.width;
            frame->height = view.height;
        } else {
            scrollX = 0;
            scrollY = height ? -float(core->StartY()) / height : 0;
        }
    }

    void display(bool premultiplied) {
        layout();
        if (!alive || busy || !host || !host->texture || !host->blit) return;
        if (pending) {
            const unsigned id = host->texture(host->context, frame->width, frame->height);
            if (!id || !gl.SubmitToTexture(*frame, id, premultiplied)) return;
            pending = false; ready = true; frame.reset();
        }
        if (!ready) return;
        host->blit(host->context, -1, scroll ? 0 : originX, scroll ? 0 : originY,
            scroll ? view.width : width, scroll ? view.height : height, 1);
        for (auto& icon : icons) {
            const int x = icon.x + originX, y = icon.y + originY;
            if (scroll && (x >= view.width || y >= view.height || x+icon.size <= 0 || y+icon.size <= 0)) continue;
            host->blit(host->context, icon.id, x, y, icon.size, icon.size, icon.smooth);
        }
    }

    void action(int id, const NeoStrArgs& args) {
        auto n = args.number;
        auto a = integer(n[0]), b = integer(n[1]), c = integer(n[2]);
        auto text = [&] { return copy(args.text[0]); };
        switch (id) {
        case 0: view.width = std::clamp(a, 1, 32767); view.height = std::clamp(b, 1, 32767); updateHotspot(); break;
        case 1: {
            auto next = text();
            if (managed && (raw.empty() || !next.starts_with(raw))) tagIndex = 0;
            raw = std::move(next);
            break;
        }
        case 2: row = int16_t(a); break;
        case 3: col = int16_t(a); break;
        case 4: align = (align & ~3) | a; break;
        case 5: align = (align & ~12) | a; break;
        case 6: raw += text(); break;
        case 7: raw += u"\r\n"; raw += text(); break;
        case 8: hotspot = HotSpotPos(a); view.hotX = b; view.hotY = c; updateHotspot(); return;
        case 9: view.sx = float(n[0]); view.sy = float(n[1]); return;
        case 10: view.sx = float(a) / view.width; view.sy = float(b) / view.height; return;
        case 11: view.angle = float(std::fmod(n[0], 360.)); return;
        case 12: return; // resource resolution calls NeoStr_Font
        case 13: case 18:
            link = {a, id == 18, text()};
            if (global) { app->link = link; ++app->icons; }
            break;
        case 14: iconX = float(n[0]); iconY = float(n[1]); break;
        case 15: iconScale = float(n[0]); break;
        case 16: smooth = a; break;
        case 17: vertical = a; break;
        case 19: {
            if (!iconParams || a == -1) return;
            auto& images = app->images;
            if (b >= 0 && (c || !images.contains(a))) images[a] = b;
            const auto it = images.find(a);
            if (it != images.end()) iconResult = it->second;
            return;
        }
        case 20: flags = unsigned(a); break;
        case 21: break;
        case 22: ++app->icons; break;
        case 23: layout(); return;
        case 24:
            options.visibleRatio = std::clamp(n[0], 0., 1.);
            options.bIncludeAlpha = b;
            break;
        case 25: tab = uint8_t(a); tabEM = b; break;
        case 26: remarkX = float(n[0]); remarkY = float(n[1]); break;
        case 27: format.emplace(utf32_to_wide(to_utf32_string(text()))); return;
        case 28: if (format) format->AddParam(utf32_to_wide(to_utf32_string(text()))); return;
        case 29:
            if (format) {
                auto fmt = utf32_to_wide(to_utf32_string(text()));
                float value = float(n[0]);
                format->AddParam(FormatByVector<std::wstring>::GetFormatString(fmt.empty() ? L"{}" : fmt, value));
            }
            return;
        case 30: managed = false; tagIndex = size_t(a) - 1; break;
        case 31: managed = a; tagIndex = raw.empty() ? 0 : raw.size() - 1; break;
        case 32: scroll = false; break;
        case 33: scroll = true; scrollX = float(n[0]); scrollY = float(n[1]); break;
        case 34: if (!definitions.DefineFormat(to_utf32_string(text()))) return; break;
        default: return;
        }
        dirty = true;
    }

    bool condition(int id, const NeoStrArgs& args) {
        const auto name = copy(args.text[0]);
        if (id == 0) return iconParams && name == (global ? app->link : link).name;
        if (id == 1) return tagParams && name == tagName;
        if (id == 2) return tagParams != nullptr;
        if (id != 3) return false;
        layout();
        triggerName.clear(); triggerContent.clear();
        if (!core || busy || !view.sx || !view.sy) return false;
        const auto radians = view.angle * std::numbers::pi / 180.;
        const double x = args.number[0], y = args.number[1];
        const int tx = integer((x * std::cos(radians) - y * std::sin(radians)) / view.sx) + view.hotX + offsetX;
        const int ty = integer((x * std::sin(radians) + y * std::cos(radians)) / view.sy) + view.hotY + offsetY;
        if (scroll && (tx < offsetX || ty < offsetY || tx - offsetX >= view.width || ty - offsetY >= view.height))
            return false;
        const auto query = to_utf32_string(name);
        const auto hit = core->OverlapTrigger(tx, ty, query.empty() ? nullptr : query.c_str());
        if (hit == size_t(-1)) return false;
        const auto& item = core->GetCurrentTrigger(hit);
        triggerName = to_utf16_string(item.triggerName);
        triggerContent = to_utf16_string(item.content);
        return true;
    }

    double expression(int id, const NeoStrArgs& args) {
        const auto a = integer(args.number[0]), b = integer(args.number[1]);
        auto send = [&](const Text& s) { result(host, s); return 0.; };
        if ((id >= 3 && id <= 5) || id == 8 || id == 17 || id == 18) layout();
        switch (id) {
        case 0: return send(raw);
        case 1: return row;
        case 2: return col;
        case 3: return last.x;
        case 4: return last.y;
        case 5: return last.maxWidth;
        case 6: return align & 3;
        case 7: return align & 12;
        case 8: return last.totalHeight;
        case 9: return view.width;
        case 10: return view.height;
        case 11: return view.hotX;
        case 12: return view.hotY;
        case 13: return view.sx;
        case 14: return view.sy;
        case 15: return view.angle;
        case 16: return send({}); // handled by NeoStr_Font
        case 17: case 18: {
            if (busy || !core) return -1;
            const auto pos = core->GetCharPos(textMap.codePointAt(size_t(a)));
            return id == 17 ? pos.x - offsetX : pos.y - offsetY;
        }
        case 19: return iconX;
        case 20: return iconY;
        case 21: return iconScale;
        case 22: return smooth;
        case 23: return vertical;
        case 24: case 31: {
            const auto input = copy(args.text[0]);
            UnicodeIndexMap map, filtered;
            NeoStrCore filter(renderer, *this, words, style(), 0, 0, &definitions);
            const int mask = id == 24 ? a : b;
            filter.GetFormat(to_utf32_string(input, &map), mask == -1 ? flags : unsigned(mask), true);
            auto text = to_utf16_string(filter.GetText(), &filtered);
            if (id == 24) return send(text);
            return send(input.substr(0, map.sourceOffset(filter.RawPrefixEnd(filtered.prefixLength(size_t(a))))));
        }
        case 25: return send(NeoStrString::Padding(std::u16string_view(copy(args.text[0]))));
        case 26: return NeoStrString::NonCommandOffset(std::u16string_view(copy(args.text[0])), size_t(a));
        case 27: {
            // Win32 MSVC hashes the little-endian UTF-16 representation.
            uint32_t hash = 2166136261u;
            for (char16_t ch : copy(args.text[0])) {
                hash = (hash ^ (ch & 255)) * 16777619u;
                hash = (hash ^ (ch >> 8)) * 16777619u;
            }
            return int32_t(hash);
        }
        case 28: return iconParams ? int(iconParams->size()) : -1;
        case 29: return send(iconParams && size_t(a) < iconParams->size() ? to_utf16_string((*iconParams)[a]) : Text{});
        case 30: return int32_t(flags);
        case 32: return options.visibleRatio;
        case 33: return tab;
        case 34: return tabEM;
        case 35: return remarkX;
        case 36: return remarkY;
        case 37: return send(format ? to_utf16_string(format->GetFormatString()) : Text{});
        case 38: return tagParams ? int(tagParams->size()) : -1;
        case 39: return send(tagParams && size_t(a) < tagParams->size() ? to_utf16_string((*tagParams)[a]) : Text{});
        case 40: return send(tagName);
        case 41: return scrollX;
        case 42: return scrollY;
        case 43: return send(triggerName);
        case 44: return send(triggerContent);
        default: return 0;
        }
    }
};
}

struct NeoStrApp { std::shared_ptr<Resources> data = std::make_shared<Resources>(); };
struct NeoStrInstance { std::shared_ptr<Runtime> data; };

NeoStrApp* NeoStr_CreateApp() {
    try { return new NeoStrApp; } catch (...) { return nullptr; }
}
void NeoStr_DestroyApp(NeoStrApp* app) { delete app; }

NeoStrInstance* NeoStr_Create(NeoStrApp* app, const uint8_t* properties, uint32_t length, NeoStrString16 text) {
    if (!app || !properties || length < 228) return nullptr;
    try {
        Properties p{properties};
        if (!p.word(0) || !p.word(2)) return nullptr;
        return new NeoStrInstance{std::make_shared<Runtime>(app->data, p, copy(text))};
    } catch (...) { return nullptr; }
}
void NeoStr_Destroy(NeoStrInstance* instance) {
    if (!instance) return;
    instance->data->alive = false;
    instance->data->gl.ContextLost();
    delete instance;
}
int32_t NeoStr_View(NeoStrInstance* instance, NeoStrView* view) {
    if (!instance || !view) return 0;
    *view = instance->data->view;
    return 1;
}

double NeoStr_Call(NeoStrInstance* instance, const NeoStrHost* host, int32_t operation,
    int32_t id, const NeoStrArgs* input) {
    if (!instance) return 0;
    auto owner = instance->data; // A generated event may destroy its caller.
    auto& r = *owner;
    struct Restore { Runtime& r; const NeoStrHost* old; ~Restore() { r.host = old; } } restore{r, r.host};
    r.host = host;
    try {
        const NeoStrArgs empty{};
        const auto& args = input ? *input : empty;
        for (double n : args.number) if (!std::isfinite(n)) return 0;
        switch (operation) {
        case NS_CONDITION: return r.condition(id, args);
        case NS_ACTION: r.action(id, args); break;
        case NS_EXPRESSION: return r.expression(id, args);
        case NS_SET_FONT:
            r.family = copy(args.text[0]);
            r.view.fontHeight = integer(args.number[0]);
            r.view.weight = integer(args.number[1]);
            r.view.decoration = integer(args.number[2]);
            r.dirty = true;
            break;
        case NS_SET_COLOR: r.view.rgb = id & 0xffffff; r.dirty = true; break;
        case NS_FACE: result(host, r.family); break;
        case NS_TICK: {
            int x = integer(args.number[0]) - r.view.hotX, y = integer(args.number[1]) - r.view.hotY;
            if (r.clip && !r.scroll && (r.lastX != x || r.lastY != y)) r.dirty = true;
            r.lastX = x; r.lastY = y;
            r.screenW = id; r.screenH = integer(args.number[2]);
            if (r.core && r.core->GetShakeUpdateState()) { ++r.tick; r.dirty = true; }
            return r.dirty || r.pending || r.seenFonts != r.app->fonts.size()
                || (r.global && r.forceIcons && r.seenIcons != r.app->icons);
        }
        case NS_DISPLAY: r.display(id != 0); break;
        case NS_RELEASE: case NS_CONTEXT_LOST:
            if (operation == NS_RELEASE) r.gl.Release(); else r.gl.ContextLost();
            r.ready = false; r.dirty = true;
            break;
        }
    } catch (...) { r.dirty = true; return 0; }
    return 1;
}

int32_t NeoStr_Font(NeoStrInstance* instance, const NeoStrHost* host, const char* path,
    const uint8_t* bytes, uint32_t size, NeoStrString16 key, int32_t index) {
    if (!instance || (!path && !bytes) || (key.size && !key.data)) return 0;
    try {
        auto app = instance->data->app;
        if (path && index < 0 && std::ranges::find(app->paths, path) != app->paths.end()) return 1;
        Blob blob(path ? hb_blob_create_from_file_or_fail(path) :
            hb_blob_create_or_fail(reinterpret_cast<const char*>(bytes), size,
                HB_MEMORY_MODE_DUPLICATE, nullptr, nullptr), hb_blob_destroy);
        if (!blob) return 0;
        if (key.size) {
            uint8_t aes[16], iv[16];
            if (Encryption_DeriveKeyAndIv(key.data, key.size * 2, aes, iv) != ENCRYPTION_OK) return 0;
            unsigned length = 0;
            auto input = reinterpret_cast<const uint8_t*>(hb_blob_get_data(blob.get(), &length));
            auto output = std::make_unique<uint8_t[]>(length);
            size_t written = 0;
            if (Encryption_DecryptBuffer(aes, iv, input, length, output.get(), length, &written) != ENCRYPTION_OK)
                return 0;
            auto* plain = output.release();
            blob.reset(hb_blob_create_or_fail(reinterpret_cast<const char*>(plain), unsigned(written),
                HB_MEMORY_MODE_READONLY, plain, [](void* p) { delete[] static_cast<uint8_t*>(p); }), hb_blob_destroy);
            if (!blob) return 0;
        }
        const auto count = hb_face_count(blob.get());
        if (!count) return 0;
        if (index < 0) {
            app->fonts.push_back(std::move(blob));
            if (path) app->paths.emplace_back(path);
            return 1;
        }
        for (unsigned i = 0; i < count; ++i) {
            std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face(hb_face_create(blob.get(), i), hb_face_destroy);
            const auto families = NeoStrRendererOpenType::FamilyNames(face.get());
            if (size_t(index) < families.size()) {
                result(host, to_utf16_string(families[index]));
                return 1;
            }
            index -= int(families.size());
        }
    } catch (...) {}
    return 0;
}
