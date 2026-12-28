#include "AudioOutput.h"
#include <cassert>
#include <chrono>
#include <future>
#include <stdexcept>

using namespace std::chrono_literals;
using ofe::audio::PCMBuffer;
using ofe::ios::AudioOutput;

int main() {
    ofe::audio::PCMOutputClock clock;
    std::promise<void> entered, release;
    auto permission = release.get_future();
    std::atomic<int> batch{0};
    AudioOutput output(44100, 0.02, clock, [&](uint8_t* dst, size_t frames) {
        const int n = ++batch;
        assert(frames == 882);
        if (n == 1) {
            entered.set_value();
            if (permission.wait_for(3s) != std::future_status::ready)
                throw std::runtime_error("Render waited on the decoder");
        }
        if (n == 4) throw std::runtime_error("decode failed");
        const size_t count = n == 2 ? 118 : frames;
        for (size_t i = 0; i < count; ++i) {
            const int16_t pair[] = {static_cast<int16_t>(n * 1000 + i), -8192};
            std::memcpy(dst + i * sizeof(pair), pair, sizeof(pair));
        }
        return PCMBuffer::FillResult{count, (n == 3 ? 2. : 1.) / 44100., n != 1};
    });
    float left[1024]{}, right[1024]{};
    auto waitFor = [&](int expected) {
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        while (batch.load() < expected) {
            if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("PCM timeout");
            std::this_thread::yield();
        }
        output.pause(); // Wait for publication, not just the producer entering fill.
    };

    // A callback that loses try_lock emits silence and retries on the next pull.
    auto collect = [&](size_t requested, size_t expected) {
        const auto deadline = std::chrono::steady_clock::now() + 3s;
        size_t total = 0;
        while (total < expected) {
            const auto n = output.render(left + total, right + total, requested - total);
            for (size_t i = total + n; i < requested; ++i)
                assert(left[i] == 0 && right[i] == 0);
            total += n;
            if (std::chrono::steady_clock::now() > deadline) throw std::runtime_error("Render timeout");
            if (!n) std::this_thread::yield();
        }
        assert(total == expected);
    };

    output.resume(1);
    assert(entered.get_future().wait_for(3s) == std::future_status::ready);
    left[0] = 1;
    assert(output.render(left, right, 128) == 0 && left[0] == 0 && clock.position() == 0);
    release.set_value();
    waitFor(2);
    assert(clock.position() == 0);
    output.resume(1);
    collect(256, 256);
    assert(left[0] == 1000 / 32768.f && right[255] == -.25f);
    output.suspend();
    assert(output.render(left, right, 32) == 0 && output.pending());
    output.setGain(.5f);
    output.resume(1);
    collect(1024, 744);
    assert(left[0] == 1256 / 65536.f && right[0] == -.125f);
    assert(left[626] == 2000 / 65536.f && left[743] == 2117 / 65536.f);
    assert(left[744] == 0 && right[1023] == 0 && output.pending());
    assert(output.render(left, right, 64) == 0 && !output.pending());
    assert(clock.position() >= 1000. / 44100. - 1e-9);

    output.reset(2);
    output.resume(2);
    waitFor(3);
    assert(clock.position() == 2);
    output.resume(2);
    collect(128, 128);
    assert(output.pending());
    output.reset(5); // Discard a partially consumed block on seek.
    output.resume(1);
    waitFor(4);
    bool failed = false;
    try { output.pending(); } catch (const std::runtime_error&) { failed = true; }
    assert(failed && clock.position() == 5);
    output.reset(0);
    output.resume(1);
    waitFor(5);
    output.resume(1);
    collect(32, 32);
    assert(left[0] == 5000 / 65536.f);
}
