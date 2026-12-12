#include "FFMpegPlayback.h"
#include <iostream>
#include <set>

using namespace std::chrono_literals;
namespace {
std::mutex gate;
std::condition_variable changed;
std::thread::id blocked;
std::set<std::thread::id> decoders;
bool armed = false, release = false;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
}

extern "C" int __real_avcodec_receive_frame(AVCodecContext*, AVFrame*);
extern "C" int __wrap_avcodec_receive_frame(AVCodecContext* codec, AVFrame* frame) {
    if (codec->codec_type == AVMEDIA_TYPE_VIDEO) {
        std::unique_lock lock(gate);
        if (armed) {
            const auto id = std::this_thread::get_id();
            decoders.insert(id);
            if (blocked == std::thread::id{}) {
                blocked = id;
                changed.notify_all();
            }
            if (id == blocked && !changed.wait_for(lock, 3s, [] { return release; }))
                return AVERROR(ETIMEDOUT);
        }
    }
    return __real_avcodec_receive_frame(codec, frame);
}

int main(int argc, char** argv) {
    check(argc == 3, "A/V fixture required");
    FFMpegOptions options;
    options.SetThreadCount(1);
    options.flag |= FFMpegFlag_ForceNoAudio;
    {
        struct FailingDecoder final : FFMpegAdapter {
            bool& attempted;
            explicit FailingDecoder(bool& flag) : FFMpegAdapter(nullptr), attempted(flag) {}
            bool OwnsDecoderContext() const override { return true; }
            AVPixelFormat PixelFormat(const AVCodec*) override { return AV_PIX_FMT_MEDIACODEC; }
            int InitDecoder(AVCodecContext*) override {
                attempted = true;
                return AVERROR(EIO);
            }
        };
        bool attempted = false, delivered = false;
        auto hw = options;
        hw.flag = (hw.flag & ~FFMpegFlag_HWDeviceMask) | AV_HWDEVICE_TYPE_MEDIACODEC;
        hw.adapterFactory = [&](AVHWDeviceType type, AVHWDeviceContext* ctx) -> std::unique_ptr<FFMpegAdapter> {
            if (type == AV_HWDEVICE_TYPE_MEDIACODEC) return std::make_unique<FailingDecoder>(attempted);
            return FFMpegAdapterFactory(type, ctx);
        };
        FFMpegPlayback fallback(std::string(argv[1]), hw);
        check(attempted && !fallback.decoder().get_hwDecodeState()
            && !fallback.decoder().get_copyToTextureState(), "hardware failure did not select CPU output");
        check(fallback.startVideoPlayback(0, true) == 0 && fallback.waitForFirstFrame(
            [&](const unsigned char* data, int stride, int height) {
                delivered = data && stride == 64 * 4 && height == 48;
            }) == 0 && delivered, "software fallback did not deliver a packed frame");
    }
    bool rejected = false;
    try { FFMpegPlayback invalid(std::string(argv[1]), options, 0); }
    catch (const std::invalid_argument&) { rejected = true; }
    check(rejected, "zero frame slots must be rejected");
    FFMpegPlayback first(std::string(argv[1]), options, 1);
    FFMpegPlayback second(std::string(argv[1]), options, 3);
    const auto owner = std::this_thread::get_id();
    int displayed = 0;
    const auto display = [&](const unsigned char* pixels, int stride, int height) {
        check(std::this_thread::get_id() == owner, "display callback left the calling thread");
        check(pixels && stride >= 64 * 4 && height == 48, "invalid output");
        ++displayed;
    };
    { std::lock_guard lock(gate); armed = true; }
    check(first.startVideoPlayback(0, true) == 0, "deferred open failed");
    {
        std::unique_lock lock(gate);
        check(changed.wait_for(lock, 2s, [] { return blocked != std::thread::id{}; }), "decoder did not start");
    }
    check(first.get_nextFrame(display) == 0 && displayed == 0 && first.firstFramePending(),
        "a display tick waited for the blocked decoder");
    check(second.startVideoPlayback(0, true) == 0 && second.waitForFirstFrame(display) == 0,
        "another instance could not open while the first worker was blocked");
    check(displayed == 1 && !second.firstFramePending(), "waiting open did not present its first frame");
    {
        std::lock_guard lock(gate);
        check(decoders.size() == 2 && !decoders.contains(owner), "expected one decoder per instance");
        release = true;
    }
    changed.notify_all();
    auto deadline = std::chrono::steady_clock::now() + 2s;
    while (first.firstFramePending() && std::chrono::steady_clock::now() < deadline) {
        first.get_nextFrame(display);
        std::this_thread::sleep_for(1ms);
    }
    check(displayed == 2 && first.decoder().get_pause(), "deferred first frame missing while paused");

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
    check(second.startVideoPlayback(0, true) == 0, "reopen before nested seek");
    check(second.waitForFirstFrame([&](const unsigned char*, int, int) {
        second.decoder().set_volume(25);
        check(second.seek(500, AVSEEK_FLAG_BACKWARD, true, display) >= 0, "nested seek failed");
    }) == 0, "opening callback failed");
    check(second.decoder().get_videoPosition() >= 500, "opening rewind overwrote callback seek");
    for (size_t slots : {size_t{1}, FFMpegPlayback::defaultSlotCount, size_t{3}}) {
        FFMpegPlayback player(std::string(argv[1]), options, slots);
        check(player.startVideoPlayback(0, true) == 0 && player.waitForFirstFrame(display) == 0,
            "opening with configured queue");
        player.decoder().set_pause(false);
        check(player.get_nextFrame(display, false) >= 0, "prefetch with configured queue");
        check(player.seek(500, AVSEEK_FLAG_BACKWARD, true, display) >= 0, "cancel configured queue");
        check(player.get_nextFrame(display, false) >= 0 && player.decoder().get_videoPosition() >= 500,
            "queued frame survived seek");
    }
    // The MPEG-4 fixture has two B-frames between reference frames and starts at PTS zero.
    FFMpegPlayback reordered(std::string(argv[1]), options, 3);
    check(reordered.startVideoPlayback(0, true) == 0 && reordered.waitForFirstFrame(display) == 0,
        "B-frame preview");
    int frames = 0;
    while (!reordered.decoder().get_finishState() && frames < 13) {
        reordered.get_nextFrame([&](const unsigned char*, int, int) {
            check(std::abs(reordered.decoder().get_videoPosition() - frames * 100) <= 1,
                "queued output did not follow presentation order");
            ++frames;
        }, false);
    }
    check(frames == 12, "missing reordered frame at EOF");
    check(reordered.startVideoPlayback(500, true) == 0 && reordered.waitForFirstFrame(display) == 0 &&
        std::abs(reordered.decoder().get_videoPosition() - 500) <= 1,
        "accurate opening selected the frame ending at the target");
    // Pull real PCM concurrently. A short audio track must not freeze the video tail.
    FFMpegOptions avOptions;
    avOptions.SetThreadCount(1);
    FFMpegPlayback av(std::string(argv[2]), avOptions);
    auto& decoder = av.decoder();
    check(decoder.has_audio() && av.startVideoPlayback(0, true) == 0 &&
        av.waitForFirstFrame(display) == 0, "A/V opening");
    decoder.set_pause(false);
    std::atomic_bool stop{false};
    std::atomic_int samples{0};
    std::thread audio([&] {
        std::array<uint8_t, 441 * 4> pcm{};
        auto next = std::chrono::steady_clock::now();
        while (!stop) {
            samples += decoder.audio_fillData(pcm.data(), pcm.size(), std::memset,
                [](void* dst, const void* src, size_t n, int) { std::memcpy(dst, src, n); });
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
    check(samples > 0 && !early && last >= 1000 && decoder.playback_finished(),
        "synchronized video failed to follow audio through its tail");
    std::cout << "PASS: independent decode workers, both opening policies, seek and drain\n";
}
