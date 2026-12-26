#include "FFMpegPlayback.h"
#include <cerrno>
#include <iostream>
#include <stdexcept>
#include <utility>

// Observe the effective MOV option after FFmpeg consumes the input dictionary.
static int expectedEditList = -1, observedOpens = 0;
extern "C" decltype(avformat_open_input) __real_avformat_open_input;
extern "C" int __wrap_avformat_open_input(AVFormatContext** ctx, const char* url,
    const AVInputFormat* fmt, AVDictionary** opts) {
    const int result = __real_avformat_open_input(ctx, url, fmt, opts);
    if (result >= 0 && expectedEditList >= 0) {
        int64_t value = -1;
        if (av_opt_get_int((*ctx)->priv_data, "ignore_editlist", 0, &value) >= 0 && value == expectedEditList)
            ++observedOpens;
    }
    return result;
}

// Linker wrappers inject source/codec errors without adding production test hooks.
static int openError = 0, filterError = 0, swrError = 0;
extern "C" int __real_avcodec_open2(AVCodecContext*, const AVCodec*, AVDictionary**);
extern "C" int __wrap_avcodec_open2(AVCodecContext* ctx, const AVCodec* codec, AVDictionary** opts) {
    if (openError && ctx->codec_type == AVMEDIA_TYPE_VIDEO) return std::exchange(openError, 0);
    return __real_avcodec_open2(ctx, codec, opts);
}
extern "C" int __real_avfilter_graph_config(AVFilterGraph*, void*);
extern "C" int __wrap_avfilter_graph_config(AVFilterGraph* graph, void* log) {
    if (filterError) return std::exchange(filterError, 0);
    return __real_avfilter_graph_config(graph, log);
}
extern "C" int __real_swr_init(SwrContext*);
extern "C" int __wrap_swr_init(SwrContext* ctx) {
    if (swrError) return std::exchange(swrError, 0);
    return __real_swr_init(ctx);
}

// Simulate hardware-first lookup without passing a synthetic codec to FFmpeg.
static AVCodec hardwareFirst{};
static const AVCodec* realVideo = nullptr;
static bool hardwarePreferred = false;
extern "C" int __real_av_find_best_stream(AVFormatContext*, AVMediaType, int, int, const AVCodec**, int);
extern "C" int __wrap_av_find_best_stream(AVFormatContext* ctx, AVMediaType type, int wanted,
    int related, const AVCodec** decoder, int flags) {
    const int ret = __real_av_find_best_stream(ctx, type, wanted, related, decoder, flags);
    if (hardwarePreferred && type == AVMEDIA_TYPE_VIDEO && ret >= 0 && decoder) {
        realVideo = *decoder;
        hardwareFirst.id = realVideo->id;
        hardwareFirst.capabilities = AV_CODEC_CAP_HARDWARE;
        *decoder = &hardwareFirst;
    }
    return ret;
}
extern "C" const AVCodec* __real_avcodec_find_decoder(AVCodecID);
extern "C" const AVCodec* __wrap_avcodec_find_decoder(AVCodecID id) {
    if (hardwarePreferred && id == hardwareFirst.id) {
        hardwarePreferred = false;
        return &hardwareFirst;
    }
    return __real_avcodec_find_decoder(id);
}

// Supply a hardware configuration even on hosts without MediaCodec.
static bool simulateHardware = false;
extern "C" const AVCodecHWConfig* __real_avcodec_get_hw_config(const AVCodec*, int);
extern "C" const AVCodecHWConfig* __wrap_avcodec_get_hw_config(const AVCodec* codec, int index) {
    static const AVCodecHWConfig config{AV_PIX_FMT_MEDIACODEC,
        AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX, AV_HWDEVICE_TYPE_MEDIACODEC};
    if (simulateHardware && !index) return &config;
    return __real_avcodec_get_hw_config(codec, index);
}

struct Probe {
    bool active = false, queuedVideo = false, receivedBeforeSend = false;
    std::exception_ptr readException;
    int readError = 0, sendError = 0, reads = 0, sends = 0, receives = 0;
    bool missingPts = false, missingDuration = false;
    int flushes = 0;
    bool refuseFlush = false;
    bool refuse = false, buffered = false, retried = false;
    int64_t timestamp = 0;
    int64_t rejectedPos = -1;
    const uint8_t* rejected = nullptr;
} probe;

// Override only timing metadata. Record native seek requests without moving the fixture.
struct SeekCase {
    int64_t origin, ms, expected;
    int scale;
};
static const SeekCase* timing = nullptr;
extern "C" int __real_avformat_find_stream_info(AVFormatContext*, AVDictionary**);
extern "C" int __wrap_avformat_find_stream_info(AVFormatContext* ctx, AVDictionary** opts) {
    const int ret = __real_avformat_find_stream_info(ctx, opts);
    if (ret < 0 || !timing) return ret;
    ctx->start_time = timing->origin;
    ctx->duration = AV_NOPTS_VALUE;
    auto* video = ctx->streams[0];
    video->duration = AV_NOPTS_VALUE;
    video->nb_frames = 0;
    video->time_base = {1, timing->scale};
    return ret;
}

struct SeekProbe {
    bool simulateByteSeek = false;
    int frameCalls = 0, fileCalls = 0, flags = 0;
    int64_t target = 0;
} seeks;

extern "C" int __real_av_seek_frame(AVFormatContext*, int, int64_t, int);
extern "C" int __real_avformat_seek_file(AVFormatContext*, int, int64_t, int64_t, int64_t, int);

extern "C" int __wrap_av_seek_frame(AVFormatContext* ctx, int stream, int64_t target, int flags) {
    ++seeks.frameCalls;
    seeks.flags = flags;
    seeks.target = target;
    if (timing) return AVERROR(EIO);
    if (seeks.simulateByteSeek && (flags & AVSEEK_FLAG_BYTE)) return 0;
    return __real_av_seek_frame(ctx, stream, target, flags);
}

extern "C" int __wrap_avformat_seek_file(AVFormatContext* ctx, int stream,
                                        int64_t low, int64_t target, int64_t high, int flags) {
    ++seeks.fileCalls;
    seeks.flags = flags;
    seeks.target = target;
    if (timing) return AVERROR(EIO);
    return __real_avformat_seek_file(ctx, stream, low, target, high, flags);
}

extern "C" int __real_av_read_frame(AVFormatContext*, AVPacket*);
extern "C" int __real_avcodec_send_packet(AVCodecContext*, const AVPacket*);
extern "C" int __real_avcodec_receive_frame(AVCodecContext*, AVFrame*);

extern "C" int __wrap_av_read_frame(AVFormatContext* context, AVPacket* packet) {
    if (probe.active) {
        ++probe.reads;
        if (probe.readException) std::rethrow_exception(probe.readException);
        if (probe.readError) return std::exchange(probe.readError, 0);
    }
    const int result = __real_av_read_frame(context, packet);
    if (probe.active && result >= 0
        && context->streams[packet->stream_index]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        probe.queuedVideo = true;
    return result;
}

extern "C" int __wrap_avcodec_send_packet(AVCodecContext* context, const AVPacket* packet) {
    if (probe.active && context->codec_type == AVMEDIA_TYPE_VIDEO) {
        ++probe.sends;
        if (!packet) {
            ++probe.flushes;
            if (std::exchange(probe.refuseFlush, false)) {
                probe.buffered = true;
                return AVERROR(EAGAIN);
            }
        }
        if (packet && std::exchange(probe.refuse, false)) {
            probe.rejectedPos = packet->pos;
            probe.rejected = packet->data;
            probe.buffered = true;
            return AVERROR(EAGAIN);
        }
        if (probe.rejected) {
            probe.retried = packet && packet->pos == probe.rejectedPos && packet->data == probe.rejected && !probe.buffered;
            probe.rejected = nullptr;
        }
        probe.queuedVideo = false;
        if (probe.sendError) return std::exchange(probe.sendError, 0);
    }
    return __real_avcodec_send_packet(context, packet);
}

extern "C" int __wrap_avcodec_receive_frame(AVCodecContext* context, AVFrame* frame) {
    if (probe.active && context->codec_type == AVMEDIA_TYPE_VIDEO) {
        ++probe.receives;
        if (std::exchange(probe.buffered, false)) {
            av_frame_unref(frame);
            frame->width = context->width;
            frame->height = context->height;
            frame->format = AV_PIX_FMT_YUV420P;
            frame->best_effort_timestamp = probe.timestamp;
            const int result = av_frame_get_buffer(frame, 0);
            if (result >= 0) std::memset(frame->buf[0]->data, 0, frame->buf[0]->size);
            return result;
        }
        if (probe.queuedVideo) probe.receivedBeforeSend = true;
    }
    const int result = __real_avcodec_receive_frame(context, frame);
    if (result == 0 && probe.missingPts && context->codec_type == AVMEDIA_TYPE_VIDEO) {
        frame->best_effort_timestamp = frame->pts = AV_NOPTS_VALUE;
        frame->repeat_pict = 1;
        if (probe.missingDuration) frame->duration = 0;
    }
    return result;
}

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    check(argc == 2, "audio/video fixture required");
    {
        PacketQueue queue;
        AVPacket packet{};
        check(queue.get(&packet) == QUEUE_WAITING, "empty queue must request input");
        check(av_new_packet(&packet, 4) == 0, "packet allocation failed");
        packet.pts = 42;
        auto* data = packet.data;
        queue.put(&packet);
        queue.finish();
        check(!packet.buf && queue.get(&packet) == 1 && packet.data == data && packet.pts == 42,
              "queued packet must survive input EOF");
        av_packet_unref(&packet);
        check(queue.get(&packet) == 0, "drained queue must signal EOF");
        queue.flush();
        check(queue.get(&packet) == QUEUE_WAITING, "flush must clear EOF");
    }
    FFMpegOptions options;
    options.flag = FFMpegFlag_ForceNoAudio;
    options.SetThreadCount(2);
    for (bool custom : {false, true}) {
        for (int enabled : {1, 0}) {
            auto configured = options;
            if (enabled) configured.demuxerOptions["ignore_editlist"] = "1";
            if (custom) configured.createInput = ofe::avio::makeInput<ofe::files::Reader>(
                ofe::files::openRead(std::string(argv[1])));
            observedOpens = 0;
            expectedEditList = enabled;
            FFMpeg player(std::string(argv[1]), configured);
            check(player.get_videoFrame(0, true, [](auto, int, int) {}) >= 0 && observedOpens == 2,
                  "wrong demuxer option on playback or preview");
            expectedEditList = -1;
        }
    }
    // EIO and the legacy filter failure category both have value -5 on Linux.
    for (bool filter : {false, true}) {
        (filter ? filterError : openError) = AVERROR(EIO);
        try {
            FFMpeg player{std::string(argv[1])};
            check(false, "injected initialization failure was ignored");
        } catch (const FFMpegException& ex) {
            check(ex.avError == AVERROR(EIO) && ex._flag == (filter
                ? FFMpegException_FilterInitFailed : FFMpegException_InitFailed), "native error/category collision");
        }
    }
    {
        FFMpeg player(std::string(argv[1]), options);
        int frames = 0;
        auto frame = [&](auto, int, int) { ++frames; };
        openError = AVERROR(EIO);
        check(player.get_videoFrame(0, true, frame) == AVERROR(EIO) && !frames, "preview open error");
        check(player.get_videoFrame(0, true, frame) >= 0 && frames == 1, "preview retry after failed open");
    }
    {
        FFMpeg player{std::string(argv[1])};
        player.set_pause(false);
        uint8_t block[512]{};
        swrError = AVERROR(ENOMEM);
        auto fill = [&] {
            return player.audio_fillData(block, sizeof(block), std::memset,
                [](void* dst, const void* src, size_t n, int) { std::memcpy(dst, src, n); });
        };
        check(fill() == 0 && !swrError, "resampler failure must silence the audio callback");
        check(fill() == sizeof(block), "resampler retry after failed initialization");
    }
    {
        hardwarePreferred = true;
        FFMpegPlayback player(std::string(argv[1]), options);
        check(!hardwarePreferred && !player.decoder().get_hwDecodeState(),
              "disabled hardware decode must skip a hardware-only default");
        bool delivered = false;
        check(player.open(0, true, [&](const unsigned char* data, int, int) { delivered = data != nullptr; }) == 0
              && delivered, "missing software frame with hardware decode disabled");
    }
    enum class Fault { create, emptyDevice, open, sharedOpen, firstFrame };
    for (auto fault : {Fault::create, Fault::emptyDevice, Fault::open, Fault::sharedOpen, Fault::firstFrame}) {
        struct Device final : FFMpegDevice {
            Fault fault;
            mutable int attempts = 0, configured = 0;
            mutable AVBufferRef* probe = nullptr;
            ~Device() override { av_buffer_unref(&probe); }
            explicit Device(Fault fault) : fault(fault) {}
            const AVCodec* SelectDecoder(const AVCodec* codec, AVHWDeviceType) const override {
                return codec == &hardwareFirst ? realVideo : codec;
            }
            bool Shareable() const override { return fault != Fault::open; }
            int Create(AVBufferRef** device, AVHWDeviceType type) const override {
                ++attempts;
                if (fault == Fault::create) return AVERROR(EIO);
                if (fault == Fault::emptyDevice) return 0;
                av_buffer_unref(&probe);
                probe = av_buffer_allocz(sizeof(AVHWDeviceContext));
                if (!probe) return AVERROR(ENOMEM);
                reinterpret_cast<AVHWDeviceContext*>(probe->data)->type = type;
                *device = av_buffer_ref(probe);
                return *device ? 0 : AVERROR(ENOMEM);
            }
            int ConfigureDecoder(AVCodecContext* ctx) const override {
                ++configured;
                check(ctx->hw_device_ctx != nullptr, "decoder must retain device");
                if (fault == Fault::firstFrame) {
                    // Let the real software codec open, then fail its first packet.
                    av_buffer_unref(&ctx->hw_device_ctx);
                    ctx->get_format = avcodec_default_get_format;
                    return 0;
                }
                openError = AVERROR(EIO);
                return 0;
            }
        };
        auto device = std::make_shared<Device>(fault);
        auto hw = options;
        hw.flag |= AV_HWDEVICE_TYPE_MEDIACODEC | FFMpegFlag_CopyToTexture | FFMpegFlag_SharedHardWareDevice;
        hw.outputFormat = AV_PIX_FMT_RGBA;
        hw.device = device;
        hardwarePreferred = fault == Fault::open;
        simulateHardware = true;
        if (fault == Fault::firstFrame) {
            auto create = [&](const FFMpegOptions& opt) {
                return std::make_unique<FFMpegPlayback>(std::string(argv[1]), opt);
            };
            auto player = create(hw);
            simulateHardware = false;
            FFMpeg::hw_releaseSharedHardwareDevice();
            int frames = 0;
            auto start = [&] {
                return FFMpegPlayback::openWithFallback(player, hw, create, 0, true,
                    [&](auto data, int, int) { if (data) ++frames; });
            };
            probe = {};
            probe.active = true;
            probe.readError = AVERROR(EIO);
            check(start() == AVERROR(EIO) && player->decoder().get_hwDecodeState() && !frames,
                  "input failure must not reopen the player");
            probe.sendError = AVERROR(EIO);
            check(start() == 0 && !player->decoder().get_hwDecodeState() && frames == 1,
                  "first hardware packet failure must deliver one software frame");
            probe.active = false;
            continue;
        }
        FFMpegPlayback player(std::string(argv[1]), hw);
        if (fault == Fault::sharedOpen) {
            FFMpegPlayback second(std::string(argv[1]), hw);
            check(device->configured == 2 && !second.decoder().get_hwDecodeState(), "shared device software retry");
            FFMpeg::hw_releaseSharedHardwareDevice();
        }
        check(!hardwarePreferred, "hardware-first lookup must retry a software decoder");
        simulateHardware = false;
        check(device->attempts == 1 && !openError, "device creation and reuse");
        if (device->probe) check(av_buffer_get_ref_count(device->probe) == 1, "device reference leaked");
        else check(device->configured == 0, "configured an invalid device");
        check(!player.decoder().get_hwDecodeState() && !player.decoder().get_copyToTextureState(),
            "failed hardware initialization must release and reopen");
        bool delivered = false;
        check(player.open(0, true,
            [&](const unsigned char* data, int stride, int rows) {
                delivered = data && stride == 64 * 4 && rows == 48 && data[3] == 255;
            }) == 0 && delivered, "software RGBA after hardware open failure");
    }
    for (const SeekCase& test : {SeekCase{AV_NOPTS_VALUE, 1001, 1001, 1000},
                                 SeekCase{0, 9, 810, 90000},
                                 SeekCase{50, 1, 13, 12800},
                                 SeekCase{-1500, 1, 0, 1000}}) {
        timing = &test;
        FFMpeg player(std::string(argv[1]), options);
        check(player.get_videoFrameCount() == 0, "unknown duration must not invent a frame count");
        for (int flags : {SeekFlags, -AVSEEK_FLAG_BACKWARD}) {
            seeks = {};
            check(player.set_videoPosition(test.ms, flags) == AVERROR(EIO)
                && seeks.target == test.expected && seeks.flags == std::abs(flags), "integer seek target");
        }
        seeks = {};
        check(player.set_videoPosition(INT64_MAX, SeekFlags) == AVERROR(ERANGE)
            && !seeks.frameCalls, "overflow must not reach the demuxer");
        timing = nullptr;
    }
    for (int sign : {1, -1}) {
        FFMpeg player(std::string(argv[1]), options);
        for (int custom : {0, SeekFlag_NoGoto, SeekFlag_NoRevert, SeekFlag_CustomMask}) {
            int frames = 0;
            seeks = {};
            const int flags = sign * (AVSEEK_FLAG_BACKWARD | custom);
            check(player.seek(0, flags, true, [&](auto, int, int) { ++frames; }) >= 0, "seek failed");
            check(frames == (custom & SeekFlag_NoGoto ? 0 : 1), "NoGoto policy");
            const int calls = custom ? 1 : 2;
            check(seeks.frameCalls == (sign > 0 ? calls : 0) && seeks.fileCalls == (sign < 0 ? calls : 0)
                && seeks.flags == AVSEEK_FLAG_BACKWARD, "seek API, native flags and zero rewind");
        }
        seeks = {};
        player.set_videoPosition(12345, sign * (AVSEEK_FLAG_BYTE | SeekFlag_NoGoto));
        check(seeks.flags == AVSEEK_FLAG_BYTE && seeks.target == 12345, "unscaled byte offset");
    }
    {
        FFMpeg player(std::string(argv[1]), options);
        seeks.simulateByteSeek = true;
        check(player.set_videoPosition(12345, AVSEEK_FLAG_BYTE) == 0, "byte seek setup");
        seeks.simulateByteSeek = false;
        // While paused the master stays at zero. Only a real PTS can rebase it.
        auto schedule = [](double pts, double master) {
            return pts > master ? FFMpeg::VideoAction::wait : FFMpeg::VideoAction::skip;
        };
        const FFMpeg::VideoTiming missing{std::numeric_limits<double>::quiet_NaN(), 0.04};
        player.consumeVideoSlot(nullptr, missing, false, 0, schedule);
        check(player.consumeVideoSlot(nullptr, missing, false, 0, schedule) == FFMpeg::VideoAction::wait,
              "missing timestamps bypassed the master clock after byte seek");
        player.consumeVideoSlot(nullptr, {2.0, 0.04}, false, 0, schedule);
        check(player.get_videoPosition() == 2000, "first valid PTS did not anchor byte seek");
    }
    {
        FFMpeg player(std::string(argv[1]), options);
        auto frame = [](auto, int, int) {};
        seeks = {};
        check(player.seek(0, -SeekFlag_NoGoto, true, frame) >= 0
            && seeks.fileCalls == 1 && seeks.flags == 0, "negative custom flags select seek_file even at zero");
        check(player.seek(0, INT_MIN, true, frame) == AVERROR(EINVAL), "invalid flag magnitude");
        check(player.seek(0, AVSEEK_FLAG_BACKWARD, true, [&](auto, int, int) {
            check(player.seek(500, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "nested seek");
        }) >= 0 && player.get_videoPosition() >= 500, "outer rewind overwrote nested seek");
    }
    for (bool preview : {false, true}) {
        FFMpeg player(std::string(argv[1]), options);
        int frames = 0;
        auto frame = [&](auto, int, int) { ++frames; };
        probe = {};
        probe.active = probe.refuse = true;
        if (preview) {
            probe.timestamp = -1000000; // Earlier than the target, retry within forwardFrame.
            check(player.get_videoFrame(0, true, frame) >= 0 && frames == 1, "preview retry");
        } else {
            check(player.seek(0, AVSEEK_FLAG_BACKWARD | SeekFlag_NoRevert, true, frame) >= 0
                && frames == 1 && !probe.retried, "seek finishes on buffered output");
            player.get_nextFrame(frame);
        }
        check(probe.retried, "rejected video packet must be retried after receive");
        probe.active = false;
    }
    for (bool preview : {false, true}) {
        FFMpeg player(std::string(argv[1]), options);
        probe = {};
        probe.active = probe.refuseFlush = true;
        int frames = 0;
        auto frame = [&](auto, int, int) { ++frames; };
        const int result = preview ? player.get_videoFrame(1100, true, frame)
                                   : player.seek(1100, AVSEEK_FLAG_BACKWARD, true, frame);
        check(result >= 0 && frames == 1 && probe.flushes == 2, "retry rejected EOF then drain");
        if (!preview) {
            player.get_nextFrame(frame);
            check(player.get_finishState() && frames == 1 && probe.flushes == 2,
                "resume drain after seek without resending EOF");
        }
        probe.active = false;
    }
    // At 10 fps a repeated field adds 50 ms only when duration is unknown.
    for (bool missingDuration : {false, true}) {
        FFMpeg player(std::string(argv[1]), options);
        probe = {};
        probe.missingPts = true;
        probe.missingDuration = missingDuration;
        int frames = 0;
        auto frame = [&](auto, int, int) { ++frames; };
        check(player.get_nextFrame(frame) == 0 && player.get_nextFrame(frame) == 0 && frames == 2,
            "decode two untimestamped frames");
        check(std::abs(player.get_videoPosition() - (missingDuration ? 150 : 100)) <= 1,
            "missing PTS must advance by one frame duration");
    }
    {
        FFMpegPlayback player(std::string(argv[1]), options);
        probe = {};
        probe.active = true;
        probe.readError = AVERROR(EAGAIN);
        int frames = 0;
        auto frame = [&](auto, int, int) { ++frames; };
        check(player.open(0, true, frame) == 0 && frames == 1, "retry opening once after EAGAIN");
        probe.active = false;
    }
    for (bool allocation : {true, false}) {
        FFMpegPlayback player(std::string(argv[1]), options);
        probe = {};
        probe.active = true;
        probe.readException = allocation ? std::make_exception_ptr(std::bad_alloc{})
                                         : std::make_exception_ptr(std::runtime_error("read failed"));
        bool delivered = false;
        auto frame = [&](auto, int, int) { delivered = true; };
        bool failed = false;
        try { failed = player.open(0, true, frame) == AVERROR(ENOMEM) && allocation; }
        catch (const std::runtime_error&) { failed = !allocation; }
        probe.active = false;
        check(failed && !delivered, "failed future must not deliver an opening frame");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!delivered && std::chrono::steady_clock::now() < deadline) {
            check(player.get_nextFrame(frame) == 0, "retry after worker exception");
            std::this_thread::yield();
        }
        check(delivered, "no frame after worker exception");
    }
    for (int scenario = 0; scenario < 4; ++scenario) {
        probe = {};
        FFMpeg player(std::string(argv[1]), options);
        player.set_audioTempo(1);
        int frames = 0;
        auto frame = [&](const unsigned char*, int, int) { ++frames; };
        probe.readError = scenario == 1 ? AVERROR(EAGAIN) : scenario == 2 ? AVERROR(EIO) : 0;
        probe.sendError = scenario == 3 ? AVERROR(EPERM) : 0;
        probe.active = true;
        const int result = player.get_nextFrame(frame);
        if (scenario == 1) {
            check(result == 0 && frames == 0 && probe.reads == 1
                && probe.sends == 0 && probe.receives == 0 && !player.get_finishState(),
                "temporary source starvation defers one tick without finishing or spinning");
        } else if (scenario >= 2) {
            const int error = scenario == 2 ? AVERROR(EIO) : AVERROR(EPERM);
            check(result == error && result != AVERROR_EOF && frames == 0 && !player.get_finishState(),
                "real IO/codec errors remain distinct from queue states and EOF");
        }
        if (scenario <= 1) {
            for (int budget = 0; frames == 0 && budget < 100; ++budget) player.get_nextFrame(frame);
            check(frames == 1 && probe.sends > 0 && !probe.receivedBeforeSend,
                "queued packets are submitted before receiving; playback resumes after EAGAIN");
        }
        probe.active = false;
    }
    std::cout << "PASS: Send First, deferred input, IO/codec error propagation and EOF separation\n";
}
