#include "Mixer.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <codecvt>
#include <locale>
#include <map>
#include <ranges>
#include <SoundTouchDLL.h>
#include "StringSplit.h"
#include "Base64.h"
#include "MusicScore.h"
#include "BinaryData.h"

// Scope MSVC's message-taking exception constructor and the file provider
// strictly to the unmodified Windows header.
#define exception(message) runtime_error(message)
#define SDL_RWFromFile(name, mode) SDL_RWFromFile(SourceBinding::active->path.c_str(), mode)
#include "Definition.h"
#undef SDL_RWFromFile
#undef exception

namespace ofe::audio {
namespace {
std::atomic<uint64_t> nextId{1};
std::wstring wide(const std::string& s) {
    return std::wstring_convert<std::codecvt_utf8<wchar_t>>{}.from_bytes(s);
}
void checkChannel(int c) {
    if (c < 0 || c > 4095) throw std::invalid_argument("Invalid channel");
}
}

struct Mixer::State {
    GlobalData core;
    struct View { std::wstring access, binary; size_t offset, size; };
    std::map<std::string, View> views;
    std::map<AudioData*, uint64_t> leases;
    std::vector<AudioData*> interrupted;
    bool suspended = false;
    ~State() {
        // A shared device can survive this client. Detach callbacks before
        // GlobalData and its SoundTouch instance go away.
        for (auto* audio : core.pAudioDatas) {
            Mix_HookMusicStreamFinished(audio->pMusic, nullptr, nullptr);
            Mix_HaltMusicStream(audio->pMusic);
            audio->bHook = false;
        }
    }
};
Mixer::Mixer() : state(std::make_unique<State>()) {}
Mixer::~Mixer() = default;

uint64_t Mixer::play(const std::string& name, const std::string& path, int c, bool ex, int loops, int fade) {
    checkChannel(c);
    auto& g = state->core;
    auto file = wide(name);
    // Desktop FromMem strings contain process pointers. Only ever construct
    // them locally from checked ranges, never accept one from a Fusion event.
    if (file.starts_with(L"FromMem_")) throw std::invalid_argument("Desktop address");
    if (name.starts_with("ofe-mixer-memory://")) {
        const auto& v = state->views.at(name);
        file = GetFromHandledMemoryName(&g.binaryData, v.access.c_str(), v.binary.c_str(), v.offset, v.size);
    }
    SourceBinding bind(path);
    bool ok = ex ? g.PlayExclusive(file.c_str(), L"", c, loops, fade)
                 : g.PlayMixing(file.c_str(), L"", c, loops, fade);
    if (!ok) throw std::runtime_error(Mix_GetError());
    auto* audio = g.pAudioDatas.back();
    if (state->suspended) {
        g.PauseAudio(audio->pMusic);
        state->interrupted.push_back(audio);
    }
    return state->leases[audio] = nextId++;
}
void Mixer::update() {
    auto& g = state->core;
    g.AudioUpdate();
    auto gone = [&](auto* a) { return std::ranges::find(g.pAudioDatas, a) == g.pAudioDatas.end(); };
    std::erase_if(state->leases, [&](const auto& entry) { return gone(entry.first); });
    std::erase_if(state->interrupted, gone);
}
std::vector<uint64_t> Mixer::liveVoices() const {
    std::vector<uint64_t> ids;
    for (auto* a : state->core.pAudioDatas) ids.push_back(state->leases.at(a));
    return ids;
}
void Mixer::setSuspended(bool value) {
    if (value == state->suspended) return;
    state->suspended = value;
    auto& g = state->core;
    if (value) {
        for (auto* a : g.pAudioDatas) if (g.AudioPlaying(a) && !g.AudioPaused(a)) {
            g.PauseAudio(a->pMusic);
            state->interrupted.push_back(a);
        }
    } else {
        for (auto* a : state->interrupted) g.ResumeAudio(a->pMusic);
        state->interrupted.clear();
    }
}
void Mixer::action(int op, int c, bool ex, double a, double b, const std::string& text) {
    checkChannel(c);
    auto& g = state->core;
    int x = op == 6 || op == 8 ? 0 : static_cast<int>(a);
    int y = op == 8 ? 0 : static_cast<int>(b);
    switch (op) {
    case 2: return ex ? g.SetExclusiveVolume(c,x) : g.SetMixingVolume(c,x);
    case 3: return ex ? g.StopExclusive(c,x) : g.StopMixing(c,x);
    case 4: case 5: {
        if (state->suspended) {
            // A user pause during an OS interruption must survive reactivation.
            auto remember = [&](AudioData* audio) {
                if (!audio) return;
                std::erase(state->interrupted, audio);
                if (op == 5) state->interrupted.push_back(audio);
            };
            if (ex) {
                if (size_t(c) < g.exclusiveChannel.size()) remember(g.exclusiveChannel[c]);
            } else g.MixingIterateChannel(c, remember);
            return;
        }
        if (op == 4) return ex ? g.PauseExclusive(c) : g.PauseMixing(c);
        return ex ? g.ResumeExclusive(c) : g.ResumeMixing(c);
    }
    case 6: return g.SetExclusivePosition(c,a);
    case 7: g.StopAllExclusive(x); return g.StopAllMixing(x);
    case 8: return g.SetExclusiveABLoop(c,a,b);
    case 9: {
        auto score = wide(text);
        auto notes = MusicScore::GetNote(score);
        if (x && notes.empty()) throw std::invalid_argument("Empty score");
        return g.SetMixingChannelScore(c,x != 0,notes,float(b));
    }
    case 13: return g.SetMasterVolume(x);
    case 14: return ex ? g.SetExclusiveEffectPanning(c,x,y) : g.SetMixingEffectPanning(c,x,y);
    case 15: return ex ? g.SetExclusiveEffectPosition(c,x,y) : g.SetMixingEffectPosition(c,x,y);
    case 16: return ex ? g.SetExclusiveEffectDistance(c,x) : g.SetMixingEffectDistance(c,x);
    default: throw std::invalid_argument("Unknown action");
    }
}
bool Mixer::condition(int op, int c, bool ex, const std::string& name) {
    checkChannel(c);
    auto& g = state->core;
    switch (op) {
    case 0: return ex ? g.ExclusiveChannelPlaying(c) : g.MixingChannelPlaying(c);
    case 1: return !(g.ExclusiveChannelPlaying() || g.MixingChannelPlaying());
    case 2: return g.ExclusiveChannelFadingState(c) == MIX_NO_FADING;
    case 3: return ex ? g.ExclusiveChannelPaused(c) : g.MixingChannelPaused(c);
    case 4: return !(g.ExclusiveChannelPaused() || g.MixingChannelPaused());
    case 5: return !(ex ? g.ExclusiveChannelPlaying(c) : g.MixingChannelPaused(c)) || condition(3,c,ex);
    case 6: return unreferenced(name);
    default: return false;
    }
}
double Mixer::number(int op, int c, bool ex, const std::string& name) {
    checkChannel(c);
    auto& g = state->core;
    switch (op) {
    case 0: return ex ? g.GetExclusiveVolume(c) : g.GetMixingVolume(c);
    case 1: return condition(0,c,ex);
    case 2: return g.GetExclusivePosition(c);
    case 3: return g.GetExclusiveDuration(c);
    case 4: return ex ? g.GetExclusiveChannelID(wide(name).c_str()) : g.GetMixingChannelID(wide(name).c_str());
    case 9: return g.GetMasterVolume();
    case 10: case 11: {
        auto [l,r] = ex ? g.GetExclusiveEffectPanning(c) : g.GetMixingEffectPanning(c);
        return op == 10 ? l : r;
    }
    case 12: return std::get<0>(ex ? g.GetExclusiveEffectPosition(c) : g.GetMixingEffectPosition(c));
    case 13: return ex ? g.GetExclusiveEffectDistance(c) : g.GetMixingEffectDistance(c);
    default: return 0;
    }
}
std::string Mixer::channelName(int c) {
    checkChannel(c);
    auto name = state->core.GetExclusiveChannelName(c);
    return name ? ConvertWStrToStr(name, CP_UTF8) : "";
}
void Mixer::cache(const std::string& name, const std::string& path, bool replace) {
    SourceBinding bind(path);
    auto key = wide(name);
    auto& data = state->core.binaryData;
    if (replace) {
        if (data.UpdateData(key,L""))
            std::erase_if(state->views,[&](const auto& item){return item.second.binary == key;});
    } else if (!data.AddData(key,L"")) throw std::runtime_error("Cannot read binary");
}
bool Mixer::unreferenced(const std::string& name) const {
    return state->core.binaryData.DataNotReferenced(wide(name));
}
void Mixer::erase(const std::string& name) {
    auto& data = state->core.binaryData;
    if (name.empty()) data.ReleaseData();
    else data.ReleaseData(wide(name));
    std::erase_if(state->views,[&](const auto& item){return !data.GetAddress(item.second.binary);});
}
std::string Mixer::memoryName(const std::string& access, const std::string& binary, int64_t offset, int64_t size) {
    auto& data = state->core.binaryData.pDatas;
    auto it = data.find(wide(binary));
    if (it == data.end()) return {};
    auto length = it->second.pDecrypt->GetOutputDataLength();
    if (offset < 0 || size <= 0 || uint64_t(offset) > length || uint64_t(size) > length-offset)
        throw std::invalid_argument("Binary view outside loaded data");
    auto token = "ofe-mixer-memory://" + std::to_string(nextId++);
    state->views.emplace(token,State::View{wide(access),it->first,size_t(offset),size_t(size)});
    return token;
}
}
