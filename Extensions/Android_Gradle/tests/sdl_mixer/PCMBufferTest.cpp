#include "PCMBuffer.h"
#include <atomic>
#include <chrono>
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
    std::vector<uint8_t> samples;
    samples.reserve(8);
    const auto sink = [&](const uint8_t* data, size_t frames) noexcept {
        samples.insert(samples.end(), data, data + frames);
    };
    check(queue.read(2, sink) == 2, "Output blocked behind producer");
    check(queued == 2, "Partial read did not update pending frames");
    unblock.set_value();
    waitUntil([&] { return queued == 6; });
    waitUntil([&] { return queue.read(6, sink) == 6; });
    check(samples == std::vector<uint8_t>({1, 1, 1, 1, 2, 2, 2, 2}), "PCM order changed");
    check(queued == 0, "EOF drained with queued PCM");
    check(queue.read(1, sink) == 0, "EOF returned extra PCM");

    queue.reset();
    check(queue.read(1, sink) == 0, "Reset left output active");
    queue.resume();
    waitUntil([&] { return queued == 4; });
    queue.reset();
    check(queued == 0, "Reset retained PCM from the old source position");
    queue.rethrowError();

    PCMBuffer failing(4, 1, 2, [](uint8_t*, size_t) -> PCMBuffer::FillResult {
        throw std::invalid_argument("decode failure");
    });
    failing.resume();
    bool propagated = false;
    waitUntil([&] {
        try { failing.rethrowError(); }
        catch (const std::invalid_argument&) { propagated = true; }
        return propagated;
    });
}
