#pragma once
#include "FFMpeg.h"
#include <functional>
#include <condition_variable>
#include <deque>
#include <exception>
#include <future>

class FFMpegPlayback {
public:
    static constexpr size_t minSlotCount = 2;
    static constexpr size_t defaultSlotCount = 2;

private:
    static size_t checkedSlotCount(size_t slots) {
        if (slots < minSlotCount) throw std::invalid_argument("Video playback needs at least two frame slots");
        return slots;
    }

    // A large forward jump may be a discontinuity. Late frames can still be replaced.
    static bool canSynchronize(double diff) {
        return std::isfinite(diff) && diff < AV_NOSYNC_THRESHOLD;
    }

    const size_t slotCount;
    FFMpeg core;
    using OutputClock = std::function<double()>;
    OutputClock outputClock;
    double pictureEnd = 0;
    // Owner-thread snapshot. Polling position must not wait for an audio
    // producer that holds the decoder lock during a network read.
    int64_t videoPositionMs = 0;

    int repositioned(int result) {
        if (result >= 0 && outputClock) videoPositionMs = core.get_videoPosition();
        return result;
    }
    // The owner presents frames. While it is away the decoder can retire a frame
    // only once a decoded successor is due on the same playback clock.
    // A future publishes the frame and propagates a decoder exception to the owner.
    struct VideoDecodeQueue {
        struct Slot {
            AVFrame* frame = av_frame_alloc();
            FFMpeg::VideoTiming timing{};
            bool decoderFailed = false;
            std::shared_future<int> result;
            Slot() = default;
            Slot(const Slot&) = delete;
            Slot& operator=(const Slot&) = delete;
            ~Slot() { av_frame_free(&frame); }
        };
        FFMpeg& core;
        const OutputClock& outputClock;
        std::vector<Slot> slots;
        bool rolling = false;
        size_t head = 0, count = 0;
        std::mutex mutex;
        std::condition_variable changed;
        std::deque<std::packaged_task<int()>> jobs;
        std::exception_ptr workerFailure;
        bool stopping = false;
        std::thread worker;

        VideoDecodeQueue(FFMpeg& decoder, const OutputClock& clock, size_t capacity)
            : core(decoder), outputClock(clock), slots(capacity) {
            for (const auto& slot : slots)
                if (!slot.frame) throw std::bad_alloc();
            worker = std::thread([this] {
                std::unique_lock lock(mutex);
                for (;;) {
                    if (stopping) return;
                    if (jobs.empty()) {
                        if (rolling && count) {
                            try {
                                const auto delay = advance();
                                if (!jobs.empty()) continue;
                                if (delay.count() > 0) {
                                    changed.wait_for(lock, delay);
                                    continue;
                                }
                            } catch (...) {
                                // Refilling the queue can also throw outside a packaged task.
                                workerFailure = std::current_exception();
                                rolling = false;
                            }
                        }
                        changed.wait(lock);
                        continue;
                    }
                    auto job = std::move(jobs.front());
                    jobs.pop_front();
                    lock.unlock();
                    job();
                    lock.lock();
                }
            });
        }

        void fill(size_t limit) {
            while (count < limit) {
                auto& slot = slots[(head + count) % slots.size()];
                std::packaged_task<int()> job([this, &slot] {
                    try {
                        return core.readVideoSlot(slot.frame, slot.timing, slot.decoderFailed);
                    } catch (const std::bad_alloc&) {
                        return AVERROR(ENOMEM);
                    }
                });
                auto result = job.get_future().share();
                jobs.push_back(std::move(job));
                slot.result = std::move(result);
                ++count;
                changed.notify_one();
            }
        }

        Slot* readyNext() {
            if (count < 2) return nullptr;
            auto& next = slots[(head + 1) % slots.size()];
            return next.result.wait_for(std::chrono::seconds(0)) == std::future_status::ready
                ? &next : nullptr;
        }

        // Called under mutex. Never retire the last picture on EOF, a timestamp
        // discontinuity or a missing PTS. The owner handles those cases.
        std::chrono::milliseconds advance() {
            using namespace std::chrono;
            auto& current = slots[head];
            if (current.result.get() < 0) return milliseconds(0);
            auto next = readyNext();
            if (!next || next->result.get() < 0) return milliseconds(0);
            const double pts = next->timing.pts;
            if (!(pts > current.timing.pts)) return milliseconds(0);
            double clock, speed;
            if (!core.videoClockSnapshot(clock, speed)) return milliseconds(2);
            if (outputClock) clock = outputClock();
            if (speed <= 0 || !canSynchronize(pts - clock)) return milliseconds(0);
            if (pts > clock) {
                const auto delay = duration<double>((pts - clock) / speed);
                return (std::min)(milliseconds(50), std::chrono::ceil<milliseconds>(delay));
            }
            pop();
            fill(slots.size());
            return milliseconds(0);
        }

        void discard() {
            {
                std::lock_guard lock(mutex);
                rolling = false;
                jobs.clear();
                workerFailure = nullptr;
            }
            while (count) {
                auto& slot = slots[head];
                if (slot.result.valid()) slot.result.wait();
                pop();
            }
        }

        void pop() {
            av_frame_unref(slots[head].frame);
            head = (head + 1) % slots.size();
            --count;
        }

        ~VideoDecodeQueue() {
            discard();
            {
                std::lock_guard lock(mutex);
                stopping = true;
            }
            changed.notify_one();
            worker.join();
        }
    };

    std::unique_ptr<VideoDecodeQueue> videoWorker;
    bool openingFrameFailed = false;
    bool accurateOpening = true;
    int64_t openingMs = 0;
    bool rewindAfterOpeningFrame = false;
    bool opening = true;
    void setOpening(bool value) { opening = value; core.pauseForVideoPreroll(value); }
    double openingNextClock = 0;
    uint64_t generation = 0;
    void cancelVideoJobs() {
        ++generation;
        if (!videoWorker) {
            setOpening(false);
            return;
        }
        core.interruptVideoRead(true);
        videoWorker->discard();
        core.interruptVideoRead(false);
        setOpening(false);
    }

    int presentQueuedVideo(const FrameDataCallBack& callback) try {
        auto& queue = *videoWorker;
        if (!opening && core.get_finishState()) {
            if (!core.get_loopState()) return 0;
            cancelVideoJobs();
            const int result = core.set_videoPosition();
            if (result < 0) return result;
        }
        std::unique_lock lock(queue.mutex);
        if (queue.workerFailure) std::rethrow_exception(queue.workerFailure);
        queue.rolling = !opening;
        if (!opening) queue.fill(slotCount);
        queue.changed.notify_one();
        while (queue.count) {
            auto& slot = queue.slots[queue.head];
            if (!opening && slot.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return 0;

            // Blocking calls never roll the queue. Let the worker take the job.
            if (opening) lock.unlock();
            const int result = slot.result.get();
            if (opening) lock.lock();
            if (result >= 0) {
                using Action = FFMpeg::VideoAction;
                double framePts = 0;
                const auto action = core.consumeVideoSlot(slot.frame, slot.timing, opening, openingNextClock,
                    [&](double pts, double master) {
                        framePts = pts;
                        if (opening) {
                            openingNextClock = pts + slot.timing.duration;
                            // A frame covers [pts, pts + duration); the next frame owns the boundary.
                            const double openingTarget = openingMs / 1000.0;
                            const bool endsBeforeTarget = openingNextClock < openingTarget ||
                                NearlyEqualDBL(openingNextClock, openingTarget);
                            return accurateOpening && endsBeforeTarget ? Action::skip : Action::display;
                        }
                        // Use the same output snapshot for both display and replacement.
                        const double clock = outputClock ? outputClock() : master;
                        const double diff = pts - clock;
                        const double threshold = (std::max)(slot.timing.duration, AV_SYNC_THRESHOLD);
                        if (canSynchronize(diff)) {
                            // A long frame duration is a late-drop allowance, not permission to display early.
                            if (diff > 0.001) return Action::wait;
                            // Only drop a late picture if a decoded replacement exists.
                            auto next = queue.readyNext();
                            if (!next) return Action::display;
                            if (next->result.get() < 0) return Action::display;
                            if (next->timing.pts > pts)
                                return next->timing.pts <= clock ? Action::skip : Action::display;

                            // Fall back to duration only when the PTS interval is unusable.
                            if (diff > -AV_NOSYNC_THRESHOLD && diff <= -threshold) return Action::skip;
                        }
                        return Action::display;
                    });
                if (action == Action::wait) return 0;
                if (outputClock) {
                    videoPositionMs = static_cast<int64_t>(framePts * 1000);
                    if (action == Action::display) pictureEnd = framePts + slot.timing.duration;
                }
                if (action == Action::skip) {
                    queue.pop();
                    queue.fill(opening ? 1 : slotCount);
                    continue;
                }
            }
            queue.pop();
            if (result == AVERROR_EOF && !opening) core.finishVideoSlots();
            if (result == AVERROR(EAGAIN)) {
                if (!opening) return 0;
                lock.unlock();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                lock.lock();
                queue.fill(1);
                continue;
            }
            if (result < 0) {
                openingFrameFailed = opening && slot.decoderFailed;
                lock.unlock();
                cancelVideoJobs();
                return result;
            }
            if (queue.rolling) queue.fill(slotCount);
            lock.unlock();
            const bool wasOpening = opening;
            const bool rewind = wasOpening && rewindAfterOpeningFrame;
            const unsigned char* pixels = nullptr;
            int stride = 0, height = 0;
            bool updated = false;
            const int delivered = core.deliverVideoSlot([&](const unsigned char* data, int pitch, int rows) {
                pixels = data;
                stride = pitch;
                height = rows;
                updated = true;
            });
            if (delivered < 0) {
                openingFrameFailed = wasOpening;
                cancelVideoJobs();
                return delivered;
            }
            if (wasOpening && !updated) {
                lock.lock();
                queue.fill(1);
                continue;
            }
            if (wasOpening) setOpening(false);
            const auto beforeCallback = generation;
            if (updated) callback(pixels, stride, height);
            return rewind && generation == beforeCallback ? repositioned(core.set_videoPosition(0, SeekFlags)) : 0;
        }
        return 0;
    } catch (...) {
        // Unwind the queue lock before discarding a failed shared_future.
        cancelVideoJobs();
        throw;
    }

    void queueFirstFrame() {
        std::lock_guard lock(videoWorker->mutex);
        videoWorker->fill(1);
        setOpening(true);
    }

public:
    int open(int64_t ms, bool accurate, const FrameDataCallBack& callback) {
        openingFrameFailed = false;
        if (!callback) return AVERROR(EINVAL);
        if (core.holdingPreviewImage()) {
            // Conversion released the original frame. Decode a fresh copy without
            // repositioning the exhausted playback decoder.
            bool delivered = false;
            const int result = core.get_videoFrame(0, false, [&](const unsigned char* data, int pitch, int rows) {
                delivered = true;
                callback(data, pitch, rows);
            });
            if (result < 0) return result;
            return delivered ? 0 : AVERROR_INVALIDDATA;
        }
        if (!videoWorker) videoWorker = std::make_unique<VideoDecodeQueue>(core, outputClock, slotCount);
        else cancelVideoJobs();
        const bool single = core.isSingleFrame();
        ms = (std::max)(int64_t{0}, ms);
        if (!single) {
            const int result = core.set_videoPosition(ms, SeekFlags);
            if (result < 0) return result;
        }
        accurateOpening = accurate && !single;
        openingMs = ms;
        openingNextClock = ms / 1000.0;
        rewindAfterOpeningFrame = !single && ms == 0;
        queueFirstFrame();
        return get_nextFrame(callback);
    }

    // Called before the audio device starts pulling from the player.
    template<class Factory>
    static int openWithFallback(std::unique_ptr<FFMpegPlayback>& player, const FFMpegOptions& options,
                                Factory create, int64_t ms, bool accurate, const FrameDataCallBack& callback) {
        const int result = player->open(ms, accurate, callback);
        if (result >= 0 || !player->openingFrameFailed || !player->core.get_hwDecodeState()
            || result == AVERROR(ENOMEM) || result == AVERROR_EXIT) return result;

        auto retry = options;
        if (!retry.TryNextDecoder()) return result;
        auto software = create(retry);
        software->core.set_sdl_volume(player->core.get_sdl_volume());
        const int tempo = software->core.set_audioTempo(player->core.get_audioTempo());
        if (tempo < 0) return tempo;
        software->outputClock = player->outputClock;
        player = std::move(software);
        return player->open(ms, accurate, callback);
    }

    template<class Path>
    explicit FFMpegPlayback(const Path& path, const FFMpegOptions& options = {},
                            size_t slots = defaultSlotCount)
        : slotCount(checkedSlotCount(slots)), core(path, options) {}

    FFMpegPlayback(uint8_t* data, size_t length, const FFMpegOptions& options = {},
                   size_t slots = defaultSlotCount)
        : slotCount(checkedSlotCount(slots)), core(data, length, options) {}

    ~FFMpegPlayback() { cancelVideoJobs(); }
    FFMpeg& decoder() { return core; }

    // A custom AVIO owner can hold its interrupt flag until both workers
    // are idle, then clear it before the actual seek starts reading.
    void stopVideoReads() {
        if (videoWorker) cancelVideoJobs();
    }

    // Install before starting the video worker. The adapter owns the timebase
    // and keeps it alive for both the presentation thread and the queue.
    void setOutputClock(OutputClock clock) {
        if (videoWorker) throw std::logic_error("Cannot replace an active playback clock");
        outputClock = std::move(clock);
    }

    int64_t videoPosition() const {
        return outputClock ? videoPositionMs : core.get_videoPosition();
    }

    double playbackClock() {
        return outputClock ? outputClock() * 1000.0 : core.get_playbackClock();
    }
    int seek(int64_t ms, int flags, bool accurate, const FrameDataCallBack& callback) {
        if (!ValidSeekFlags(flags)) return AVERROR(EINVAL);
        if (!videoWorker && opening) {
            // A direct seek can present the first picture before a worker exists.
            return repositioned(core.seek(ms, flags, accurate, [&](const unsigned char* data, int pitch, int rows) {
                setOpening(false);
                callback(data, pitch, rows);
            }));
        }
        cancelVideoJobs();
        const int result = repositioned(core.seek(ms, flags, accurate, callback));
        if (result >= 0) pictureEnd = 0;
        return result;
    }
    // A loop boundary can also deliver a picture. Report both to the binding.
    enum Tick { Idle = 0, Frame = 1, End = 2, Looped = 4 };

    // Wait for the audio tail as well as the last picture. Windows' fluent
    // video loop continues to use get_nextFrame directly.
    int tick(bool loop, bool accurate, const FrameDataCallBack& callback, bool audioPending = false) {
        if (core.get_pause()) return Idle;
        int events = Idle;
        auto present = [&](const unsigned char* data, int pitch, int rows) {
            events |= Frame;
            callback(data, pitch, rows);
        };
        if (!core.get_finishState()) {
            const int result = get_nextFrame(present);
            if (result < 0 && result != AVERROR_EOF) return result;
            if (events & Frame) return events;
        }
        if (audioPending || !core.playback_finished()) return Idle;
        if (outputClock && outputClock() < pictureEnd) return Idle;
        if (!loop) return End;

        cancelVideoJobs();
        core.pauseForVideoPreroll(true);
        struct ResumeAudio {
            FFMpeg& core;
            ~ResumeAudio() { core.pauseForVideoPreroll(false); }
        } resume{core};
        const int result = repositioned(core.seek(0, AVSEEK_FLAG_BACKWARD, accurate, present));
        if (result >= 0) pictureEnd = 0;
        return result < 0 ? result : events | Looped;
    }

    int get_nextFrame(const FrameDataCallBack& callback) {
        if (core.holdingPreviewImage()) return 0;
        if (!videoWorker) {
            videoWorker = std::make_unique<VideoDecodeQueue>(core, outputClock, slotCount);
            if (opening) queueFirstFrame();
        }
        const int result = presentQueuedVideo(callback);
        core.holdCompletedImage();
        return result;
    }
};