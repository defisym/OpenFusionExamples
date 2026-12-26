#pragma once
#include <SDL.h>
#include <SDL_mixer.h>
#include <memory>
#include <string>
#include <vector>
#include <cstdint>
namespace ofe::audio {
class Mixer final {
    struct State;
    std::unique_ptr<State> state;
public:
    Mixer();
    ~Mixer();
    Mixer(const Mixer&) = delete;
    uint64_t play(const std::string& name, const std::string& path, int channel, bool excl, int loops, int fade);
    void update();
    void setSuspended(bool value);
    std::vector<uint64_t> liveVoices() const;
    void action(int op, int channel, bool excl, double a = 0, double b = 0, const std::string& text = "");
    bool condition(int op, int channel, bool excl, const std::string& name = "");
    double number(int op, int channel, bool excl, const std::string& name = "");
    std::string channelName(int channel);
    void cache(const std::string& name, const std::string& path, bool replace);
    void erase(const std::string& name);
    bool unreferenced(const std::string& name) const;
    std::string memoryName(const std::string& access, const std::string& binary, int64_t offset, int64_t size);
};
}

