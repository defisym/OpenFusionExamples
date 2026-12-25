#pragma once

#include "AudioRuntime.h"
#include "PCMBuffer.h"
#include <SDL_audio.h>
#include <atomic>
#include <cstring>
#include <utility>
#include <memory>
#ifdef __ANDROID__
#include <android/log.h>
#endif

namespace ofe::audio {

// SDL Mixer X device and stream lifetime remain in AudioRuntime.
class SDLBufferedPCM {
public:
    static constexpr size_t frameBytes = 2 * sizeof(int16_t);

    SDLBufferedPCM(size_t blockFrames, size_t blockCount, PCMBuffer::Fill fill)
        : buffer(blockFrames, frameBytes, blockCount, std::move(fill),
              [this](PCMBuffer::State state) noexcept {
                  exhausted = state.ended && !state.frames;
              }),
          stream(OFEAudio_CreatePullPCM(render, this)) {}

    ~SDLBufferedPCM() {
        OFEAudio_DestroyPCM(stream);
#ifdef __ANDROID__
        if (buffer.underruns() || buffer.lockMisses())
            __android_log_print(ANDROID_LOG_DEBUG, "OFE.PCM", "underruns=%u lock_misses=%u",
                buffer.underruns(), buffer.lockMisses());
#endif
    }

    void suspend() {
        OFEAudio_PCMState(stream, 0, 1, 1);
        clock->pause();
        running = false;
        buffer.suspend();
    }

    void pause() {
        suspend();
        buffer.pause();
    }

    void resume(double speed) {
        if (running) return;
        clock->resume(speed);
        running = true;
        buffer.resume();
        OFEAudio_PCMState(stream, 1, 1, 1);
    }

    void reset(double positionMs) {
        pause();
        buffer.reset();
        OFEAudio_PCMReset(stream, positionMs);
        clock->reset(positionMs / 1000.);
        drained = false;
    }

    // Called by the owner. Flush takes the stream mutex after the final pull,
    // including any conversion work following the queue's empty notification.
    bool pending(double speed) {
        buffer.rethrowError();
        if (drained) return false;
        if (!exhausted) return true;
        OFEAudio_PCMFlush(stream);
        if (OFEAudio_PCMPending(stream)) return true;
        clock->finish(speed);
        drained = true;
        return false;
    }

    auto outputClock() const { return [source = clock] { return source->position(); }; }
    void setVolume(int gain) noexcept { volume = gain; }

private:
    std::shared_ptr<PCMOutputClock> clock = std::make_shared<PCMOutputClock>();
    std::atomic_bool exhausted{false};
    bool running = false, drained = false;
    PCMBuffer buffer;
    std::atomic_int volume{SDL_MIX_MAXVOLUME};
    void* stream;

    static void render(void* user, void* data, int bytes) {
        if (bytes <= 0) return;
        auto& self = *static_cast<SDLBufferedPCM*>(user);
        auto* output = static_cast<uint8_t*>(data);
        std::memset(output, 0, bytes);
        const int gain = self.volume.load();
        double mediaSeconds = 0;
        const auto read = self.buffer.read(static_cast<size_t>(bytes) / frameBytes, [&](const uint8_t* input, size_t frames) noexcept {
            const auto size = static_cast<Uint32>(frames * frameBytes);
            SDL_MixAudioFormat(output, input, AUDIO_S16SYS, size, gain);
            output += size;
        }, &mediaSeconds);
        if (read) self.clock->submit(mediaSeconds, read / 44100.);
    }
};

} // namespace ofe::audio
