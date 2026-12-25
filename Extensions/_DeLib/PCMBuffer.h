#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace ofe::audio {

// One producer and one output callback. Lifecycle operations belong to the owner.
class PCMBuffer {
public:
    struct FillResult {
        size_t frames;
        double secondsPerFrame;
        bool endOfStream;
    };

    struct State {
        size_t frames = 0;
        double seconds = 0;
        bool filling = false;
    };

    using Fill = std::function<FillResult(uint8_t*, size_t)>;
    // The observer and read sink execute under the queue lock. They must be
    // bounded, non-throwing, and must never call back into the buffer.
    using Observe = std::function<void(State)>;

    PCMBuffer(size_t blockFrames, size_t frameBytes, size_t blockCount, Fill fill, Observe observe = {})
        : blockFrames(blockFrames), frameBytes(frameBytes), fill(std::move(fill)), observe(std::move(observe)) {
        if (!blockFrames || !frameBytes || blockCount < 2 || !this->fill ||
            blockFrames > std::vector<uint8_t>().max_size() / frameBytes)
            throw std::invalid_argument("Invalid PCM buffer configuration");
        blocks.resize(blockCount);
        for (auto& block : blocks) block.bytes.resize(blockFrames * frameBytes);
        worker = std::thread([this] { produce(); });
    }

    ~PCMBuffer() {
        {
            std::lock_guard lock(mutex);
            stopping = true;
        }
        changed.notify_all();
        worker.join();
    }

    void resume() {
        std::lock_guard lock(mutex);
        running = true;
        changed.notify_all();
    }

    void pause() {
        std::unique_lock lock(mutex);
        running = false;
        changed.wait(lock, [this] { return !filling; });
    }

    // Leave the queue paused so the owner can reposition or replace its source.
    void reset() {
        pause();
        std::lock_guard lock(mutex);
        head = count = offset = 0;
        ended = false;
        report();
    }

    void rethrowError() {
        std::lock_guard lock(mutex);
        if (error) std::rethrow_exception(error);
    }

    template<class Sink>
    size_t read(size_t frames, Sink&& sink) {
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock || !running || stopping) return 0;
        size_t readFrames = 0;
        while (readFrames < frames && count) {
            const auto& block = blocks[head];
            const auto available = std::min(frames - readFrames, block.frames - offset);
            sink(block.bytes.data() + offset * frameBytes, available);
            readFrames += available;
            offset += available;
            if (offset == block.frames) {
                offset = 0;
                head = (head + 1) % blocks.size();
                --count;
            }
        }
        if (readFrames) report();
        lock.unlock();
        if (readFrames) changed.notify_all();
        return readFrames;
    }

private:
    struct Block {
        std::vector<uint8_t> bytes;
        size_t frames = 0;
        double secondsPerFrame = 0;
    };

    const size_t blockFrames, frameBytes;
    Fill fill;
    Observe observe;
    std::vector<Block> blocks;
    std::mutex mutex;
    std::condition_variable changed;
    std::thread worker;
    size_t head = 0, count = 0, offset = 0;
    bool running = false, filling = false, ended = false, stopping = false;
    std::exception_ptr error;

    void report() {
        if (!observe) return;
        State state;
        state.filling = filling;
        for (size_t i = 0; i < count; ++i) {
            const auto& block = blocks[(head + i) % blocks.size()];
            const auto frames = block.frames - (i == 0 ? offset : 0);
            state.frames += frames;
            state.seconds += frames * block.secondsPerFrame;
        }
        observe(state);
    }

    void produce() try {
        std::unique_lock lock(mutex);
        for (;;) {
            changed.wait(lock, [this] {
                return stopping || (running && !ended && count < blocks.size());
            });
            if (stopping) return;

            // This slot stays outside the readable range until publication.
            auto& block = blocks[(head + count) % blocks.size()];
            filling = true;
            report();
            lock.unlock();
            const auto result = fill(block.bytes.data(), blockFrames);
            if (result.frames > blockFrames)
                throw std::logic_error("PCM producer returned more frames than requested");
            lock.lock();

            block.frames = result.frames;
            block.secondsPerFrame = result.secondsPerFrame;
            if (block.frames) ++count;
            filling = false;
            ended = result.endOfStream;
            report();
            changed.notify_all();
            if (!block.frames && !ended) changed.wait_for(lock, std::chrono::milliseconds(10));
        }
    } catch (...) {
        std::lock_guard lock(mutex);
        error = std::current_exception();
        filling = false;
        ended = true;
        report();
        changed.notify_all();
    }
};

} // namespace ofe::audio
