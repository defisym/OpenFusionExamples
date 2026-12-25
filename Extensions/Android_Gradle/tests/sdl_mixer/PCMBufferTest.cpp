#include "PCMBuffer.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using ofe::audio::PCMBuffer;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Predicate>
void waitUntil(Predicate predicate) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    while (!predicate()) {
        check(std::chrono::steady_clock::now() < deadline, "Timed out waiting for PCM");
        std::this_thread::sleep_for(1ms);
    }
}

int main() {
    std::promise<void> unblock;
    auto permission = unblock.get_future();
    std::atomic_size_t queued{0};
    std::atomic_bool fillingSecond{false};
    unsigned produced = 0;
    PCMBuffer queue(4, 1, 2, [&](uint8_t* output, size_t frames) {
        const auto batch = ++produced;
        if (batch == 2) {
            fillingSecond = true;
            check(permission.wait_for(3s) == std::future_status::ready, "Producer was not released");
        }
        for (size_t i = 0; i < frames; ++i) output[i] = static_cast<uint8_t>(batch);
        return PCMBuffer::FillResult{frames, 0.01, batch >= 2};
    }, [&](PCMBuffer::State state) noexcept { queued = state.frames; });

    queue.resume();
    waitUntil([&] { return fillingSecond.load(); });
    queue.suspend(); // Must return while the second read is blocked.
    check(queued == 4, "Suspend discarded buffered audio");
    queue.resume();
    std::vector<uint8_t> samples;
    samples.reserve(8);
    const auto sink = [&](const uint8_t* data, size_t frames) noexcept {
        samples.insert(samples.end(), data, data + frames);
    };
    double duration = 0;
    check(queue.read(2, sink, &duration) == 2, "Output blocked behind producer");
    check(duration == .02, "Wrong media duration for partial read");
    check(queued == 2, "Partial read did not update pending frames");
    unblock.set_value();
    waitUntil([&] { return queued == 6; });
    waitUntil([&] { return queue.read(6, sink) == 6; });
    check(samples == std::vector<uint8_t>({1, 1, 1, 1, 2, 2, 2, 2}), "PCM order changed");
    check(queued == 0, "EOF drained with queued PCM");
    check(queue.read(1, sink) == 0, "EOF returned extra PCM");
    check(queue.underruns() == 0, "EOF was counted as an underrun");

    queue.reset();
    check(queue.read(1, sink) == 0, "Reset left output active");
    queue.resume();
    waitUntil([&] { return queued == 4; });
    queue.reset();
    check(queued == 0, "Reset retained PCM from the old source position");
    queue.rethrowError();

    bool fail = true;
    PCMBuffer failing(4, 1, 2, [&](uint8_t*, size_t) -> PCMBuffer::FillResult {
        if (!fail) return {4, .01, true};
        throw std::invalid_argument("decode failure");
    });
    failing.resume();
    bool propagated = false;
    waitUntil([&] {
        try { failing.rethrowError(); }
        catch (const std::invalid_argument&) { propagated = true; }
        return propagated;
    });
    failing.reset();
    fail = false;
    failing.rethrowError();
    failing.resume();
    waitUntil([&] { return failing.read(4, [](auto, auto) {}) == 4; });

    ofe::audio::PCMOutputClock clock;
    const auto t = std::chrono::steady_clock::now();
    auto expect = [&](auto offset, double expected) {
        check(std::abs(clock.position(t + offset) - expected) < 1e-6, "Wrong PCM clock");
    };
    clock.reset(1);
    expect(0ms, 1); // Prefetch alone cannot advance playback.
    clock.submit(.02, .02, t);
    clock.submit(.02, .02, t); // Rate converter requests two blocks at once.
    expect(10ms, 1.01);
    expect(50ms, 1.04); // Underrun.
    clock.submit(.04, .02, t + 60ms);
    expect(65ms, 1.05);
    clock.pause(t + 65ms);
    expect(100ms, 1.05);
    clock.resume(2, t + 100ms);
    expect(110ms, 1.07);
    clock.finish(2, t + 115ms);
    expect(125ms, 1.10);
    clock.reset(.4);
    expect(150ms, .4);
}
