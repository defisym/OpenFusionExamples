#pragma once

#include "AudioRuntime.h"
#include "PCMBuffer.h"
#include <SDL_audio.h>
#include <atomic>
#include <cstring>
#include <utility>

namespace ofe::audio {

// SDL Mixer X device and stream lifetime remain in AudioRuntime.
class SDLBufferedPCM {
public:
    static constexpr size_t frameBytes = 2 * sizeof(int16_t);

    SDLBufferedPCM(size_t blockFrames, size_t blockCount, PCMBuffer::Fill fill, PCMBuffer::Observe observe)
        : buffer(blockFrames, frameBytes, blockCount, std::move(fill), std::move(observe)),
          stream(OFEAudio_CreatePullPCM(render, this)) {}

    ~SDLBufferedPCM() { OFEAudio_DestroyPCM(stream); }

    void pause() {
        OFEAudio_PCMState(stream, 0, 1, 1);
        buffer.pause();
    }

    void resume() {
        buffer.resume();
        OFEAudio_PCMState(stream, 1, 1, 1);
    }

    void reset(double positionMs) {
        pause();
        buffer.reset();
        OFEAudio_PCMReset(stream, positionMs);
    }

    void setVolume(int gain) noexcept { volume = gain; }
    void rethrowError() { buffer.rethrowError(); }

private:
    PCMBuffer buffer;
    std::atomic_int volume{SDL_MIX_MAXVOLUME};
    void* stream;

    static void render(void* user, void* data, int bytes) {
        if (bytes <= 0) return;
        auto& self = *static_cast<SDLBufferedPCM*>(user);
        auto* output = static_cast<uint8_t*>(data);
        std::memset(output, 0, bytes);
        const int gain = self.volume.load();
        self.buffer.read(static_cast<size_t>(bytes) / frameBytes, [&](const uint8_t* input, size_t frames) noexcept {
            const auto size = static_cast<Uint32>(frames * frameBytes);
            SDL_MixAudioFormat(output, input, AUDIO_S16SYS, size, gain);
            output += size;
        });
    }
};

} // namespace ofe::audio
