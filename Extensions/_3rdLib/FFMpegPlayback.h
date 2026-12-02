#pragma once
#include "FFMpeg.h"
#include <condition_variable>
#include <deque>
#include <future>

class FFMpegPlayback {
    static size_t checkedSlotCount(size_t slots) {
        if (!slots) throw std::invalid_argument("Video playback needs at least one frame slot");
        return slots;
    }

    const size_t slotCount;
    FFMpeg core;
    // Only the playback owner submits/consumes slots. The decoder runs their jobs in FIFO order.
    // A future publishes the frame and propagates a decoder exception to the owner.
    struct VideoDecodeQueue {
        struct Slot {
            AVFrame* frame = av_frame_alloc();
            std::shared_future<int> result;
            Slot() = default;
            Slot(const Slot&) = delete;
            Slot& operator=(const Slot&) = delete;
            ~Slot() { av_frame_free(&frame); }
        };
        std::vector<Slot> slots;
        size_t head = 0, count = 0;
        std::mutex mutex;
        std::condition_variable changed;
        std::deque<std::packaged_task<int()>> jobs;
        bool stopping = false;
        std::thread worker;

        explicit VideoDecodeQueue(size_t capacity) : slots(capacity) {
            for (const auto& slot : slots)
                if (!slot.frame) throw std::bad_alloc();
            worker = std::thread([this] {
                std::unique_lock lock(mutex);
                for (;;) {
                    changed.wait(lock, [&] { return stopping || !jobs.empty(); });
                    if (stopping) return;
                    auto job = std::move(jobs.front());
                    jobs.pop_front();
                    lock.unlock();
                    job();
                    lock.lock();
                }
            });
        }

        template<typename Decode>
        void submit(Decode decode) {
            auto& slot = slots[(head + count) % slots.size()];
            av_frame_unref(slot.frame);
            std::packaged_task<int()> job([decode, frame = slot.frame] { return decode(frame); });
            auto result = job.get_future().share();
            {
                std::lock_guard lock(mutex);
                jobs.push_back(std::move(job));
            }
            slot.result = std::move(result);
            ++count;
            changed.notify_one();
        }

        void discard() {
            {
                std::lock_guard lock(mutex);
                jobs.clear();
            }
            while (count) {
                auto& slot = slots[head];
                if (slot.result.valid()) slot.result.wait();
                av_frame_unref(slot.frame);
                pop();
            }
        }

        void pop() {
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
    bool accurateOpening = true;
    bool openingPreview = true;
    double openingTarget = 0;
    bool rewindAfterOpeningFrame = false;
    double openingPts = 0;
    double openingNextClock = 0;
    uint64_t generation = 0;
    void cancelVideoJobs() {
        ++generation;
        if (!videoWorker || !videoWorker->count) {
            core.audioPreroll = false;
            return;
        }
        core.interruptVideo = true;
        videoWorker->discard();
        core.interruptVideo = false;
        core.audioPreroll = false;
    }

    void queuePlaybackFrames() {
        while (videoWorker->count < videoWorker->slots.size()) {
            videoWorker->submit([this](AVFrame* frame) { return core.readVideoSlot(frame, false); });
        }
    }

    int presentQueuedVideo(const FrameDataCallBack& callback, bool synchronize, bool wait) {
        auto& queue = *videoWorker;
        if (!core.audioPreroll) {
            if (core.bLoop && core.bFinish) cancelVideoJobs();
            const int loop = core.handleLoop();
            if (loop < 0 || core.bFinish) return loop;
            queuePlaybackFrames();
        }
        while (queue.count) {
            auto& slot = queue.slots[queue.head];
            if (!wait && slot.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return 0;
            if (wait) slot.result.wait();

            FFMpeg::SyncState sync = FFMpeg::SyncState::SYNC_SYNC;
            int result;
            {
                if (wait) SDL_AtomicLock(&core.audioLock);
                else if (!SDL_AtomicTryLock(&core.audioLock)) return 0;
                struct Unlock {
                    SDL_SpinLock* lock;
                    ~Unlock() { SDL_AtomicUnlock(lock); }
                } unlock{&core.audioLock};
                if (!core.audioPreroll && synchronize) sync = core.get_syncState();
                if (sync == FFMpeg::SyncState::SYNC_VIDEOFASTER) return 0;
                result = slot.result.get();
                if (result >= 0 && core.audioPreroll && !openingPreview) {
                    // Legacy non-accurate open only seeks. Leave the first playback frame in its slot.
                    core.audioPreroll = false;
                    return 0;
                }
                if (result >= 0 && core.audioPreroll) {
                    openingPts = core.synchronize_video(slot.frame, core.sourceVideoPts(slot.frame, openingNextClock), openingNextClock);
                    if (accurateOpening && openingNextClock < openingTarget && !NearlyEqualDBL(openingNextClock, openingTarget)) {
                        queue.pop();
                        queueOpeningFrame();
                        if (wait) continue;
                        return 0;
                    }
                }
                if (result >= 0) {
                    if (core.audioPreroll) {
                        core.videoPts = openingPts;
                        core.videoClock = openingNextClock;
                        core.audioPts = core.videoPts;
                        core.audioClock = core.videoClock;
                    } else {
                        core.updateVideoClock(core.pVCodecContext, slot.frame);
                    }
                    av_frame_unref(core.pVLastFrame);
                    av_frame_move_ref(core.pVLastFrame, slot.frame);
                }
                queue.pop();
                if (result == AVERROR_EOF && !core.audioPreroll) {
                    core.bVideoFinish = true;
                    core.bFinish = core.bReadFinish.load();
                }
            }
            if (result == AVERROR(EAGAIN)) {
                if (core.audioPreroll) {
                    queueOpeningFrame();
                    if (wait) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                        continue;
                    }
                }
                return 0;
            }
            if (result < 0) {
                cancelVideoJobs();
                return result;
            }
            if (sync == FFMpeg::SyncState::SYNC_CLOCKFASTER) {
                av_frame_unref(core.pVLastFrame);
                continue;
            }
            const bool wasOpening = core.audioPreroll;
            const bool rewind = wasOpening && rewindAfterOpeningFrame;
            const unsigned char* pixels = nullptr;
            int stride = 0, height = 0;
            bool updated = false;
            core.convert_frame(core.pVCodecContext, core.pVLastFrame, [&](const unsigned char* data, int pitch, int rows) {
                pixels = data;
                stride = pitch;
                height = rows;
                updated = true;
            });
            if (wasOpening && !updated) {
                queueOpeningFrame();
                if (wait) continue;
                return 0;
            }
            core.audioPreroll = false;
            const auto beforeCallback = generation;
            if (updated) callback(pixels, stride, height);
            return rewind && generation == beforeCallback ? core.set_videoPosition(0, SeekFlags) : 0;
        }
        return 0;
    }

    void queueOpeningFrame() {
        const bool preview = openingPreview;
        videoWorker->submit([this, preview](AVFrame* frame) { return core.readVideoSlot(frame, preview); });
    }
public:
    int startVideoPlayback(int64_t ms, bool accurate) {
        if (!videoWorker) videoWorker = std::make_unique<VideoDecodeQueue>(slotCount);
        else cancelVideoJobs();
        const bool single = core.get_videoFrameCount() == 1;
        ms = (std::max)(int64_t{0}, ms);
        if (!single) {
            const int result = core.set_videoPosition(ms, SeekFlags);
            if (result < 0) return result;
        }
        openingPreview = accurate || single;
        accurateOpening = !single;
        openingTarget = static_cast<double>(ms) / 1000.0;
        openingNextClock = core.videoClock;
        rewindAfterOpeningFrame = !single && ms == 0;
        core.audioPreroll = true;
        queueOpeningFrame();
        return 0;
    }

    bool firstFramePending() const { return core.audioPreroll; }

    int waitForFirstFrame(const FrameDataCallBack& callback) {
        return core.audioPreroll ? presentQueuedVideo(callback, false, true) : 0;
    }
    static constexpr size_t defaultSlotCount = 2;

    template<class Path>
    explicit FFMpegPlayback(const Path& path, const FFMpegOptions& options = {},
                            size_t slots = defaultSlotCount)
        : slotCount(checkedSlotCount(slots)), core(path, options) {}

    FFMpegPlayback(uint8_t* data, size_t length, const FFMpegOptions& options = {},
                   size_t slots = defaultSlotCount)
        : slotCount(checkedSlotCount(slots)), core(data, length, options) {}

    ~FFMpegPlayback() { cancelVideoJobs(); }
    FFMpeg& decoder() { return core; }
    int seek(int64_t ms, int flags, bool accurate, const FrameDataCallBack& callback) {
        cancelVideoJobs();
        return core.seek(ms, flags, accurate, callback);
    }
    int get_nextFrame(const FrameDataCallBack& callback) {
        if (!videoWorker) videoWorker = std::make_unique<VideoDecodeQueue>(slotCount);
        return presentQueuedVideo(callback, true, false);
    }

    int get_nextFrame(const FrameDataCallBack& callback, bool synchronize) {
        if (core.heldPreviewImage) return 0;
        if (!videoWorker) videoWorker = std::make_unique<VideoDecodeQueue>(slotCount);
        const int result = presentQueuedVideo(callback, synchronize, !synchronize);
        core.holdCompletedImage();
        return result;
    }
};