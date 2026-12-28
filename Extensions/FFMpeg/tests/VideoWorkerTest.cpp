#include "FFMpegPlayback.h"
#include <algorithm>
#include <iostream>
#include <set>

using namespace std::chrono_literals;
namespace {
std::atomic<int64_t> simulatedTime{0};
std::atomic<int> decoded{0};
bool failSeek = false;
int scaleResult = 0;
std::mutex gate;
std::condition_variable changed;
std::thread::id blocked;
std::set<std::thread::id> decoders;
int blockAfter = -1;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

// Poll the public API with a fixed clock until a picture or EOF is delivered.
bool pollFrame(FFMpegPlayback& player, const FrameDataCallBack& display) {
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    bool shown = false;
    do {
        const int result = player.get_nextFrame([&](const unsigned char* pixels, int stride, int height) {
            display(pixels, stride, height);
            shown = true;
        });
        if (result == AVERROR_EOF) return false;
        check(result == 0, "unexpected playback error");
        if (shown) return true;
        std::this_thread::sleep_for(1ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("timed out waiting for a frame or EOF");
}

void blockDecoderAfter(int frames) {
    std::lock_guard lock(gate);
    decoded = 0;
    blocked = {};
    blockAfter = frames;
}

void waitForBlockedDecoder() {
    std::unique_lock lock(gate);
    check(changed.wait_for(lock, 2s, [] { return blocked != std::thread::id{}; }), "decoder did not block");
}

void releaseDecoder() {
    std::lock_guard lock(gate);
    blockAfter = -1;
    changed.notify_all();
}
}

extern "C" decltype(sws_scale) __real_sws_scale;
extern "C" int __wrap_sws_scale(SwsContext* ctx, const uint8_t* const src[], const int srcStride[],
    int y, int height, uint8_t* const dst[], const int dstStride[]) {
    if (scaleResult) return scaleResult;
    return __real_sws_scale(ctx, src, srcStride, y, height, dst, dstStride);
}

extern "C" int __real_av_seek_frame(AVFormatContext*, int, int64_t, int);
extern "C" int __wrap_av_seek_frame(AVFormatContext* ctx, int stream, int64_t target, int flags) {
    if (failSeek) {
        failSeek = false;
        return AVERROR(EIO);
    }
    return __real_av_seek_frame(ctx, stream, target, flags);
}

extern "C" int64_t __real_av_gettime_relative();
extern "C" int64_t __wrap_av_gettime_relative() {
    const auto now = simulatedTime.load();
    return now ? now : __real_av_gettime_relative();
}

extern "C" int __real_avcodec_receive_frame(AVCodecContext*, AVFrame*);
extern "C" int __wrap_avcodec_receive_frame(AVCodecContext* codec, AVFrame* frame) {
    if (codec->codec_type == AVMEDIA_TYPE_VIDEO) {
        std::unique_lock lock(gate);
        if (blockAfter >= 0 && decoded >= blockAfter) {
            const auto id = std::this_thread::get_id();
            decoders.insert(id);
            if (blocked == std::thread::id{}) {
                blocked = id;
                changed.notify_all();
            }
            if (id == blocked && !changed.wait_for(lock, 3s, [] { return blockAfter < 0; }))
                return AVERROR(ETIMEDOUT);
        }
    }
    const int result = __real_avcodec_receive_frame(codec, frame);
    if (!result && codec->codec_type == AVMEDIA_TYPE_VIDEO) ++decoded;
    return result;
}

int main(int argc, char** argv) {
    check(argc == 3, "A/V fixture required");
    FFMpegOptions options;
    options.SetThreadCount(1);
    options.flag |= FFMpegFlag_ForceNoAudio;
    for (size_t slots : {0, 1}) {
        bool rejected = false;
        try { FFMpegPlayback invalid(std::string(argv[1]), options, slots); }
        catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "a queue needs both the current frame and a successor");
    }
    FFMpegPlayback first(std::string(argv[1]), options);
    FFMpegPlayback second(std::string(argv[1]), options, 3);
    const auto owner = std::this_thread::get_id();
    int displayed = 0;
    const auto display = [&](const unsigned char* pixels, int stride, int height) {
        check(std::this_thread::get_id() == owner, "display callback left the calling thread");
        check(pixels && stride >= 64 * 4 && height == 48, "invalid output");
        ++displayed;
    };
    {
        // Core runs ahead while the output device is still playing frame 0.
        simulatedTime = 1000000;
        std::atomic<double> output{0};
        FFMpegPlayback buffered(std::string(argv[1]), options);
        buffered.setOutputClock([&] { return output.load(); });
        auto show = [](const unsigned char*, int, int) {};
        check(buffered.open(0, true, show) == 0, "open buffered playback");
        buffered.decoder().set_pause(false);
        check(pollFrame(buffered, show), "first buffered frame");
        simulatedTime += 250000;
        std::this_thread::sleep_for(30ms);
        output = .105;
        check(buffered.playbackClock() == 105, "output clock units");
        check(pollFrame(buffered, show) && buffered.decoder().get_videoPosition() == 100,
            "prefetch discarded a due frame before its replacement reached the output clock");
        check(buffered.videoPosition() == 100, "snapshot did not follow the presented frame");
        check(buffered.seek(500, AVSEEK_FLAG_BACKWARD, false, show) >= 0 &&
              buffered.videoPosition() == 500, "fast seek retained the previous position");
        simulatedTime = 0;
    }
    blockDecoderAfter(0);
    auto opening = std::async(std::launch::async, [&] {
        const auto caller = std::this_thread::get_id();
        int calls = 0;
        check(first.open(0, true, [&](const unsigned char* pixels, int, int) {
            check(pixels && std::this_thread::get_id() == caller, "opening callback left its caller");
            ++calls;
        }) == 0 && calls == 1, "open must deliver exactly one frame before returning");
        return calls;
    });
    waitForBlockedDecoder();
    check(second.open(0, true, display) == 0,
        "another instance could not open while the first worker was blocked");
    check(displayed == 1 && opening.wait_for(0ms) == std::future_status::timeout,
        "open returned while its decoder was blocked");
    {
        std::lock_guard lock(gate);
        check(decoders.size() == 2 && !decoders.contains(owner), "expected one decoder per instance");
    }
    releaseDecoder();
    displayed += opening.get();
    check(displayed == 2 && first.decoder().get_pause(), "paused open missed its first frame");
    auto deadline = std::chrono::steady_clock::now() + 2s;

    // Default zero seek displays a preview and leaves frame zero available to playback.
    first.decoder().set_pause(false);
    while (displayed == 2 && std::chrono::steady_clock::now() < deadline) {
        first.get_nextFrame(display);
        std::this_thread::sleep_for(1ms);
    }
    check(displayed == 3 && first.decoder().get_videoPosition() == 0, "opening preview consumed the playback frame");
    check(first.seek(500, AVSEEK_FLAG_BACKWARD, true, display) >= 0, "seek with an occupied slot");
    check(first.decoder().get_videoPosition() >= 500, "old frame survived seek");
    deadline = std::chrono::steady_clock::now() + 3s;
    while (!first.decoder().get_finishState() && std::chrono::steady_clock::now() < deadline) {
        first.get_nextFrame(display);
        if (first.decoder().get_videoPosition() < 500) {
            std::cerr << "after seek: " << first.decoder().get_videoPosition() << "ms\n";
            throw std::runtime_error("pre-seek frame was presented");
        }
        std::this_thread::sleep_for(1ms);
    }
    check(first.decoder().get_finishState(), "queued playback did not drain");
    check(second.open(0, true, [&](const unsigned char*, int, int) {
        second.decoder().set_volume(25);
        check(second.seek(500, AVSEEK_FLAG_BACKWARD, true, display) >= 0, "nested seek failed");
    }) == 0, "opening callback failed");
    check(second.decoder().get_videoPosition() >= 500, "opening rewind overwrote callback seek");
    for (size_t slots : {FFMpegPlayback::minSlotCount, size_t{3}}) {
        simulatedTime = 1000000;
        FFMpegPlayback player(std::string(argv[1]), options, slots);
        check(player.open(0, true, display) == 0,
            "opening with configured queue");
        player.decoder().set_pause(false);
        check(pollFrame(player, display), "prefetch with configured queue");
        check(player.seek(500, AVSEEK_FLAG_BACKWARD, true, display) >= 0, "cancel configured queue");
        simulatedTime += 100000;
        check(pollFrame(player, display) && player.decoder().get_videoPosition() >= 500,
            "queued frame survived seek");
    }
    simulatedTime = 0;
    {
        FFMpegPlayback fast(std::string(argv[1]), options);
        int calls = 0;
        auto show = [&](const unsigned char*, int, int) { ++calls; };
        check(fast.open(0, false, {}) == AVERROR(EINVAL), "empty callback bypassed first delivery");
        check(fast.open(0, false, show) == 0 && calls == 1 && fast.decoder().get_pause(),
            "paused fast open missed first frame");
        check(fast.seek(500, INT_MIN, true, show) == AVERROR(EINVAL), "invalid seek");
        failSeek = true;
        check(fast.seek(500, SeekFlags, true, show) == AVERROR(EIO) && calls == 1,
            "failed seek reopened the player");
    }
    {
        FFMpegPlayback direct(std::string(argv[1]), options);
        int calls = 0;
        auto show = [&](auto, int, int) { ++calls; };
        check(direct.seek(500, SeekFlags | SeekFlag_NoGoto, true, show) >= 0 && calls == 0,
            "NoGoto unexpectedly presented a frame");
        check(direct.get_nextFrame(show) == 0 && calls == 1, "first read after NoGoto did not wait");
    }
    {
        simulatedTime = 1000000;
        FFMpegPlayback direct(std::string(argv[1]), options);
        int calls = 0;
        auto show = [&](auto, int, int) { ++calls; };
        check(direct.seek(500, AVSEEK_FLAG_BACKWARD, true, show) >= 0 && calls == 1,
            "initial accurate seek did not present a frame");
        direct.decoder().set_pause(false);
        blockDecoderAfter(1);
        check(direct.get_nextFrame(show) == 0 && calls == 1, "second frame bypassed scheduling");
        waitForBlockedDecoder();
        direct.get_nextFrame(show);
        check(calls == 1, "ready frame presented before its PTS");
        simulatedTime += 100000;
        direct.get_nextFrame(show);
        releaseDecoder();
        check(calls == 2 && std::abs(direct.decoder().get_videoPosition() - 600) <= 1, "missing scheduled frame after seek");
    }
    // Hold the receive after the current frame, including the final EOF.
    for (const auto [frames, offsetUs] : {std::pair{2, -500}, {2, 200000}, {12, 200000}}) {
        simulatedTime = 1000000;
        FFMpegPlayback player(std::string(argv[1]), options);
        check(player.open(0, true, display) == 0,
            "late frame preview");
        player.decoder().set_pause(false);
        blockDecoderAfter(frames);
        for (int i = 1; i < frames; ++i) {
            simulatedTime = 1000000 + (i - 1) * 100000;
            check(pollFrame(player, display), "prime late frame");
        }
        player.get_nextFrame(display);
        waitForBlockedDecoder();

        int64_t shown = -1;
        auto show = [&](const unsigned char*, int, int) { shown = player.decoder().get_videoPosition(); };
        const int pts = (frames - 1) * 100;
        simulatedTime = 1000000 + pts * 1000 - 2000;
        player.get_nextFrame(show);
        check(shown == -1, "presented 2 ms early");
        simulatedTime += 2000 + offsetUs;
        player.get_nextFrame(show);
        releaseDecoder();
        check(shown == pts, "expected the only available frame within 1 ms or late");
    }
    {
        simulatedTime = 1000000;
        FFMpegPlayback player(std::string(argv[1]), options, 3);
        check(player.open(0, true, display) == 0,
            "long stall preview");
        player.decoder().set_pause(false);
        // Keep the worker busy on frame three so the owner must choose between 0 and 100 ms.
        blockDecoderAfter(2);
        player.get_nextFrame(display);
        waitForBlockedDecoder();
        simulatedTime += 15000000;
        int64_t shown = -1;
        player.get_nextFrame([&](auto, int, int) { shown = player.decoder().get_videoPosition(); });
        releaseDecoder();
        check(shown == 100, "long stall must present the latest ready frame");
    }
    for (size_t slots : {2, 3}) {
        simulatedTime = 1000000;
        FFMpegPlayback live(std::string(argv[1]), options, slots);
        int calls = 0;
        auto show = [&](const unsigned char*, int, int) {
            check(std::this_thread::get_id() == owner, "background presentation");
            ++calls;
        };
        check(live.open(0, true, show) == 0, "live open");
        live.decoder().set_pause(false);
        decoded = 0;
        deadline = std::chrono::steady_clock::now() + 2s;
        while (calls < 2 && std::chrono::steady_clock::now() < deadline) {
            live.get_nextFrame(show);
            std::this_thread::sleep_for(1ms);
        }
        check(calls == 2, "missing playback frame zero");
        // No display polls while the window is dragged. Wait for the 900ms lookahead.
        simulatedTime += 850000;
        while (decoded < 10 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(1ms);
        check(calls == 2 && decoded >= 10, "stalled display stopped decode");
        live.get_nextFrame(show);
        check(calls == 3 && live.decoder().get_videoPosition() == 800, "stale frame after drag");
        live.decoder().set_pause(true);
        simulatedTime += 2000000;
        std::this_thread::sleep_for(100ms);
        live.decoder().set_pause(false);
        simulatedTime += 50000;
        live.get_nextFrame(show);
        check(calls == 4 && live.decoder().get_videoPosition() == 900, "active pause skipped a frame");
        simulatedTime += 2000000;
        std::this_thread::sleep_for(150ms);
        live.get_nextFrame(show);
        check(calls == 5 && live.decoder().get_videoPosition() == 1100, "drag past EOF lost last frame");
        live.get_nextFrame(show);
        check(live.decoder().get_finishState(), "drag past EOF did not drain");
        check(live.tick(false, true, show) == FFMpegPlayback::End, "missing playback end");
        const bool accurate = slots == 2;
        const int events = live.tick(true, accurate, show);
        check(events == (FFMpegPlayback::Looped | (accurate ? FFMpegPlayback::Frame : 0)),
              "loop boundary or frame notification lost");
        check(calls == (accurate ? 6 : 5) && !live.decoder().get_finishState(), "loop failed to rewind");
    }
    simulatedTime = 1000000;
    // The MPEG-4 fixture has two B-frames between reference frames and starts at PTS zero.
    FFMpegPlayback reordered(std::string(argv[1]), options, 3);
    check(reordered.open(0, true, display) == 0,
        "B-frame preview");
    reordered.decoder().set_pause(false);
    int frames = 0;
    while (frames < 13) {
        if (!pollFrame(reordered, [&](const unsigned char*, int, int) {
            check(std::abs(reordered.decoder().get_videoPosition() - frames * 100) <= 1,
                "queued output did not follow presentation order");
            ++frames;
        })) break;
        simulatedTime += 100000;
    }
    simulatedTime = 0;
    check(reordered.decoder().get_finishState() && frames == 12, "missing reordered frame at EOF");
    check(reordered.open(500, true, display) == 0 &&
        std::abs(reordered.decoder().get_videoPosition() - 500) <= 1,
        "accurate opening selected the frame ending at the target");
    const auto pullPCM = [](FFMpeg& decoder, auto& pcm) {
        return decoder.audio_fillData(pcm.data(), static_cast<int>(pcm.size()), std::memset,
            [](void* dst, const void* src, size_t n, int) { std::memcpy(dst, src, n); });
    };
    FFMpegOptions avOptions;
    avOptions.SetThreadCount(1);
    for (int ms : {0, 500}) {
        FFMpegPlayback player(std::string(argv[1]), avOptions);
        check(player.open(ms, true, display) == 0,
            "accurate opening with audio");
        player.decoder().set_pause(false);
        // The continuous tone must already be audible in the first 5 ms.
        std::vector<uint8_t> pcm(TARGET_SAMPLE_RATE / 200 * TARGET_CHANNEL_NUMBER * sizeof(int16_t));
        check(pullPCM(player.decoder(), pcm) > 0 &&
            std::any_of(pcm.begin(), pcm.end(), [](uint8_t byte) { return byte != 0; }),
            "accurate opening discarded audio at the target");
    }
    // Stop requesting PCM at EOF and advance time without any display polls.
    {
        simulatedTime = 1000000;
        FFMpegPlayback live(std::string(argv[2]), avOptions);
        auto& core = live.decoder();
        check(live.open(0, true, display) == 0,
            "short audio preview");
        core.set_pause(false);
        std::vector<uint8_t> pcm(100000);
        check(pullPCM(core, pcm) > 0 && core.audio_finished(), "short PCM must fit one callback");
        decoded = 0;
        live.get_nextFrame(display);
        simulatedTime += 850000;
        deadline = std::chrono::steady_clock::now() + 2s;
        while (decoded < 10 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(1ms);
        int64_t resumed = -1;
        live.get_nextFrame([&](const unsigned char*, int, int) { resumed = core.get_videoPosition(); });
        check(resumed == 800, "worker lost time after last PCM");
        check(live.seek(0, SeekFlags, true, display) == 0, "seek after last PCM");
        simulatedTime += 100000;
        check(core.get_playbackClock() < 1, "seek must restore audio master");
    }
    {
        simulatedTime = 1000000;
        FFMpeg sync(std::string(argv[2]), avOptions);
        sync.set_pause(false);
        std::array<uint8_t, 441 * 4> pcm{};
        int64_t last = -1;
        for (int tick = 0; tick < 200 && !sync.playback_finished(); ++tick) {
            if (!sync.audio_finished()) pullPCM(sync, pcm);
            sync.get_nextFrame([&](const unsigned char*, int, int) { last = sync.get_videoPosition(); });
            simulatedTime += 10000;
        }
        check(last == 1100 && sync.playback_finished(), "synchronous video stalled after PCM");
        check(sync.get_playbackClock() >= 1199, "short audio truncated the final 100 ms frame");
    }
    simulatedTime = 0;
    FFMpegPlayback av(std::string(argv[2]), avOptions);
    auto& decoder = av.decoder();
    check(decoder.has_audio() && av.open(0, true, display) == 0, "A/V opening");
    decoder.set_pause(false);
    std::atomic_bool stop{false};
    int bytes = 0;
    std::thread audio([&] {
        std::array<uint8_t, 441 * 4> pcm{};
        auto next = std::chrono::steady_clock::now();
        while (!stop) {
            bytes += pullPCM(decoder, pcm);
            next += 10ms;
            std::this_thread::sleep_until(next);
        }
    });
    deadline = std::chrono::steady_clock::now() + 4s;
    int64_t last = -1;
    bool early = false;
    while (!decoder.playback_finished() && std::chrono::steady_clock::now() < deadline) {
        av.get_nextFrame([&](const unsigned char*, int, int) {
            last = decoder.get_videoPosition();
            early |= last > decoder.get_playbackClock() + 3;
        });
        std::this_thread::sleep_for(1ms);
    }
    stop = true;
    audio.join();
    check(bytes > 0, "no PCM output");
    check(!early, "video presented before its PTS");
    check(std::abs(last - 1100) <= 1, "missing final video frame");
    check(decoder.playback_finished(), "playback did not finish");
    // Conversion errors must reach the caller without presenting stale pixels.
    {
        FFMpegPlayback player(std::string(argv[1]), options);
        auto& core = player.decoder();
        const int before = displayed;
        scaleResult = AVERROR(EIO);
        check(core.get_nextFrame(display) == scaleResult, "synchronous conversion error");
        check(core.get_videoFrame(0, true, display) == scaleResult, "preview conversion error");
        check(player.seek(0, SeekFlags, true, display) == scaleResult, "seek conversion error");
        scaleResult = 47; // Incomplete 48-row frame.
        check(player.open(0, true, display) == AVERROR_INVALIDDATA, "partial opening frame");
        check(displayed == before, "failed conversion presented or retried");
        scaleResult = 0;
        check(player.open(0, true, display) == 0 &&
            displayed == before + 1, "reopen after conversion failure");
    }
    std::cout << "PASS: independent decode workers, synchronous first frame, seek and drain\n";
}
