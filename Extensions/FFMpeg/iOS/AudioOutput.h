#pragma once

#include "PCMBuffer.h"
#include <cmath>
#include <cstring>
#include <utility>

namespace ofe::ios {

// AVAudioSourceNode supplies non-interleaved float buffers at the source rate.
// One render thread consumes the staged block, even across short device pulls.
class AudioOutput {
    using Queue = audio::PCMBuffer;
    const double sampleRate;
    audio::PCMOutputClock& clock;
    std::mutex renderMutex;
    bool running = false;
    double speed = 1;
    std::atomic_bool emptyAtEnd{false}, drained{false};
    std::atomic<float> gain{1};
    std::vector<int16_t> samples;
    size_t offset = 0, available = 0;
    double secondsPerFrame = 0;
    Queue queue; // Join the producer before destroying its observer's state.

    static size_t blockSize(double rate, double duration) {
        // The session can still report zero before the engine is active.
        if (!std::isfinite(duration) || duration <= 0) return 1024;
        return static_cast<size_t>(std::clamp(std::ceil(rate * duration), 512., 8192.));
    }

    bool refill() {
        auto* dst = samples.data();
        double duration = 0;
        offset = 0;
        available = queue.read(samples.size() / 2, [&](const uint8_t* src, size_t frames) noexcept {
            std::memcpy(dst, src, frames * 2 * sizeof(int16_t));
            dst += frames * 2;
        }, &duration);
        if (!available) return false;
        secondsPerFrame = duration / available;
        return true;
    }

public:
    AudioOutput(double rate, double duration, audio::PCMOutputClock& time, Queue::Fill fill)
        : sampleRate(rate), clock(time), samples(2 * blockSize(rate, duration)),
          queue(samples.size() / 2, 2 * sizeof(int16_t), 2, std::move(fill),
                [this](Queue::State state) noexcept { emptyAtEnd = state.ended && !state.frames; }) {}

    void setGain(float value) { gain = value; }

    void resume(double tempo) {
        std::lock_guard lock(renderMutex);
        if (running) return;
        speed = tempo;
        clock.resume(speed);
        queue.resume();
        running = true;
    }

    // Only control operations can wait. A render racing a transition emits silence.
    void suspend() {
        std::lock_guard lock(renderMutex);
        if (!running) return;
        running = false;
        clock.pause();
        queue.suspend();
    }

    void pause() {
        suspend();
        queue.pause();
    }

    void reset(double position) {
        pause();
        queue.reset();
        offset = available = 0;
        drained = false;
        clock.reset(position);
    }

    bool pending() {
        queue.rethrowError();
        return !drained;
    }

    size_t render(float* left, float* right, size_t frames) {
        std::fill_n(left, frames, 0.f);
        std::fill_n(right, frames, 0.f);
        std::unique_lock lock(renderMutex, std::try_to_lock);
        if (!lock || !running || drained || !frames) return 0;

        // Retire the last submission on the following pull, never at decode EOF.
        if (!available && emptyAtEnd) {
            clock.finish(speed);
            drained = true;
            return 0;
        }
        const float scale = gain.load() / 32768.f;
        size_t written = 0;
        double mediaSeconds = 0;
        while (written < frames) {
            if (!available && !refill()) break;
            const auto count = std::min(available, frames - written);
            for (size_t i = 0; i < count; ++i) {
                left[written + i] = samples[2 * (offset + i)] * scale;
                right[written + i] = samples[2 * (offset + i) + 1] * scale;
            }
            offset += count;
            available -= count;
            written += count;
            mediaSeconds += count * secondsPerFrame;
        }
        if (written) clock.submit(mediaSeconds, written / sampleRate);
        return written;
    }
};

} // namespace ofe::ios
