// Compile the original Windows playback class, without JNI or the Android engine.
#include "FFMpeg.h"
#include "FFMpegMobileInput.h"
#ifdef OFE_TEST_MEDIA_CRYPTO
#include "../Android/cpp/CryptoReader.h"
#endif
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
int main(int argc, char** argv) {
    check(argc >= 3, "video and delayed audio fixtures required");
    auto options = FFMpegOptions{};

    for (const auto* path : {"video.mp4", "file:///video.mp4", "http://host/video.mp4",
                             "https://host/video.mov?file=x.mp4", "https://host/video.mp4/segment",
                             "https://host.mp4", "https://host/video.m3u8#clip.mp4"}) {
        auto local = options;
        ofe::mobile::configureNetworkInput(local, path);
        check(local.demuxerOptions.empty(), "mobile policy changed a non-HTTPS-MP4 input");
    }
    {
        auto mobile = options;
        ofe::mobile::configureNetworkInput(mobile, "HTTPS://host/path/clip.Mp4?token=abc#t=1");
        check(mobile.demuxerOptions.at("interleaved_read") == "0", "signed MP4 did not use file order");
        mobile.demuxerOptions["interleaved_read"] = "1";
        ofe::mobile::configureNetworkInput(mobile, "https://host/clip.mp4");
        check(mobile.demuxerOptions.at("interleaved_read") == "1", "overrode explicit input option");
    }

    {
        auto configured = options;
        configured.flag = AV_HWDEVICE_TYPE_D3D11VA | FFMpegFlag_CopyToTexture
            | FFMpegFlag_SharedHardWareDevice | FFMpegFlag_ForceNoAudio;
        configured.videoCodecName = "video";
        configured.audioCodecName = "audio";

        auto attempt = configured;
        check(attempt.TryNextDecoder(), "retry this file in software");
        check(attempt.flag == FFMpegFlag_ForceNoAudio && !attempt.NoOverride(), "keep non-hardware options");

        check(attempt.TryNextDecoder() && attempt.NoOverride(), "retry with default codecs");
        check(!attempt.TryNextDecoder(), "stop after default decoder");
        check(configured.UsesHardware() && !configured.NoOverride(), "preserve next file settings");
    }

    options.outputFormat = AV_PIX_FMT_RGBA;
    options.SetThreadCount(2);
    std::vector<uint8_t> block(4096);
    auto pcm = [&](FFMpeg& player) {
        return player.audio_fillData(block.data(), block.size(), std::memset,
            [](void* dst, const void* src, size_t count, int) { std::memcpy(dst, src, count); });
    };
    FFMpeg player(std::string(argv[1]), options);
    int count = 0;
    size_t bytes = 0;
    const auto frame = [&](const unsigned char* data, int stride, int height) {
        check(data && stride == 64*4 && height == 48, "tightly packed shared software conversion"); ++count;
    };
    player.set_pause(false);
    for (int budget = 0; budget < 1000; ++budget) {
        player.get_nextFrame(frame);
        const int written = pcm(player);
        bytes += written;
        if (player.get_finishState() && written == 0) break;
    }
    check(count == 12, "shared decoder drains delayed video frames");
    check(bytes >= 44100*4, "shared filter and resampler drain");
    player.set_pause(true);
    check(player.seek(400, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "fractional second seek");
    check(player.get_videoPosition() >= 400 && player.get_videoPosition() < 600, "shared seek target");
    // The fixture has twelve 100 ms frames with reordered output.
    const auto position = player.get_videoPosition();
    auto grab = [&](int ms, bool accurate = true) {
        std::vector<uint8_t> pixels;
        const int ret = player.get_videoFrame(ms, accurate, [&](const uint8_t* data, int stride, int rows) {
            check(pixels.empty() && data && stride == 64 * 4 && rows == 48, "one preview callback");
            pixels.assign(data, data + stride * rows);
        });
        check(ret == 0 && !pixels.empty(), "preview must deliver pixels");
        check(player.get_videoPosition() == position, "preview moved main playback");
        return pixels;
    };
    for (auto i = 3; i < argc; ++i) {
        auto url = FFMpeg(std::string(argv[i]), options);
        check(!url.get_memBufSrc(), "URL should use native FFmpeg IO");

        auto pixels = std::vector<uint8_t>{};
        const auto capture = [&](const uint8_t* data, int stride, int rows) {
            pixels.assign(data, data + stride * rows);
        };

        url.get_nextFrame(capture);
        check(!pixels.empty() && pixels == grab(0), "URL opening frame");
        const auto before = url.get_videoPosition();

        pixels.clear();
        check(url.get_videoFrame(600, true, capture) >= 0 && pixels == grab(600), "URL preview");
        check(url.get_videoPosition() == before, "URL preview moved main playback");

        pixels.clear();
        url.get_nextFrame(capture);
        check(!pixels.empty() && pixels == grab(100), "URL playback after preview");
    }

    check(grab(550) == grab(500) && grab(550) != grab(600), "preview covers [500, 600)");
    check(grab(550, false) == grab(0), "fast preview delivers the preceding keyframe");
    check(grab(1100) == grab(1150) && grab(1150) == grab(1199), "last frame lasts to EOF");
    count = 0;
    check(player.get_videoFrame(1200, true, frame) == AVERROR_EOF && count == 0, "no stale frame at EOF");
    check(player.seek(550, AVSEEK_FLAG_BACKWARD, true, frame) >= 0
        && player.get_videoPosition() == 500, "main seek selects the covering frame");
    check(player.seek(600, AVSEEK_FLAG_BACKWARD, true, frame) >= 0
        && player.get_videoPosition() == 600, "exact boundary belongs to the next frame");
    check(player.seek(0, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "rewind after EOF");
    count = 0;
    player.get_nextFrame(frame);
    check(count == 1 && player.get_videoPosition() == 0, "preview zero does not consume first playback frame");
    player.seek(0, AVSEEK_FLAG_BACKWARD, true, frame);
    player.get_nextFrame([&](const unsigned char*, int, int) { player.set_volume(25); });
    check(player.get_volume() == 25, "frame callbacks may reenter control methods");
    check(player.seek(200, AVSEEK_FLAG_BACKWARD, true,
        [&](const unsigned char*, int, int) { player.set_volume(50); }) >= 0,
        "seek callbacks may reenter control methods");
    check(player.get_volume() == 50, "seek callback control update");
    check(player.seek(0, AVSEEK_FLAG_BACKWARD, true, [&](const unsigned char*, int, int) {
        check(player.seek(600, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "nested accurate seek");
    }) >= 0 && player.get_videoPosition() == 600, "zero preview must not rewind a nested seek");
    player.set_pause(false);
    player.set_pause(true, false);
    check(player.get_pause(), "state-only pause updates playback state");
    FFMpeg delayed(std::string(argv[2]), options);
    delayed.set_pause(false);
    check(pcm(delayed) == static_cast<int>(block.size()), "delayed audio callback");
    check(std::all_of(block.begin(), block.end(), [](uint8_t value) { return value == 0; }),
        "delayed audio starts with output silence");
    size_t silentBytes = block.size();
    bool found = false;
    for (int i = 0; i < 30; ++i) {
        const int written = pcm(delayed);
        const auto end = block.begin() + written;
        const auto first = std::find_if(block.begin(), end, [](uint8_t value) { return value != 0; });
        silentBytes += static_cast<size_t>(first - block.begin());
        if (first != end) {
            check(silentBytes >= TARGET_SAMPLE_RATE * 4 * 0.35, "audible samples retain relative start offset");
            found = true; break;
        }
    }
    check(found, "delayed source eventually renders audio");
    // ppm_pipe has an unknown frame count and can contain multiple complete images.
    {
        std::vector<unsigned char> images;
        for (unsigned char pixel : {0, 255}) {
            const std::string header = "P6\n16 16\n255\n";
            images.insert(images.end(), header.begin(), header.end());
            images.insert(images.end(), 16 * 16 * 3, pixel);
        }
        FFMpegOptions imageOptions;
        imageOptions.SetThreadCount(1);
        FFMpeg sequence(images.data(), images.size(), imageOptions);
        std::vector<unsigned char> firstPixels;
        for (int i = 0; i < 2; ++i)
            sequence.get_nextFrame([&](const unsigned char* data, int, int) { firstPixels.push_back(data[0]); });
        check(firstPixels == std::vector<unsigned char>({0, 255}), "unknown frame count must allow a second image");
    }
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<unsigned char> memory((std::istreambuf_iterator<char>(input)), {});
    const auto original = memory;
#ifdef OFE_TEST_MEDIA_CRYPTO
    {
        const auto encrypted = std::string(argv[1]) + ".encrypted";
        std::array<uint8_t,32> material{};
        auto in = std::fopen(argv[1],"rb");
        auto out = std::fopen(encrypted.c_str(),"wb");
        check(in && out, "encrypted video fixture");
        const auto result = Encryption_EncryptFile(in,out,material.data(),material.data()+16);
        std::fclose(in);
        std::fclose(out);
        check(result == ENCRYPTION_OK, "encrypt fixture");
        auto streaming = options;

        auto source = ofe::files::openRead(encrypted);
        streaming.createInput = ofe::avio::makeInput<CryptoReader>(source, material);
        FFMpeg video(std::string{}, streaming);
        count = 0;
        video.get_nextFrame(frame);
        check(count == 1, "decrypt frame on demand");
        check(video.get_videoFrame(600, true, frame) >= 0, "encrypted preview");
        check(video.seek(0, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "encrypted rewind");
        std::remove(encrypted.c_str());
    }
#endif
    {
        auto view = ofe::avio::fromMemory(memory.data(), memory.size())();
        uint8_t first[4] = {};
        check(view->read_packet(view->opaque, first, sizeof(first)) == sizeof(first)
            && std::equal(std::begin(first), std::end(first), memory.begin()), "borrowed source read");
        check(view->seek(view->opaque, 0, AVSEEK_SIZE) == static_cast<int64_t>(memory.size()), "view size query");
        check(view->seek(view->opaque, -4, SEEK_END) == static_cast<int64_t>(memory.size()) - 4, "view seek from end");
        check(view->read_packet(view->opaque, first, sizeof(first)) == sizeof(first), "read source tail");
        check(view->read_packet(view->opaque, first, sizeof(first)) == AVERROR_EOF, "view EOF");
        check(view->seek(view->opaque, 1, SEEK_CUR) == AVERROR(EINVAL), "view rejects out-of-bounds seek");
        check(view->seek(view->opaque, 0, SEEK_SET | AVSEEK_FORCE) == 0, "view rewind");
    }
    {
        auto padded = std::vector<unsigned char>(37, 0xab);
        padded.insert(padded.end(), memory.begin(), memory.end());
        padded.resize(padded.size() + 50, 0xcd);

        auto inMemory = FFMpeg(padded.data() + 37, memory.size(), options);
        check(inMemory.get_memBufSrc() == padded.data() + 37, "preserve original cache address");
        count = 0; inMemory.get_nextFrame(frame);
        check(count == 1, "shared custom AVIO file source");
        check(inMemory.seek(500, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "custom AVIO seek");
        check(inMemory.get_videoFrame(600, true, frame) >= 0, "independent memory preview context");
        check(inMemory.seek(0, AVSEEK_FLAG_BACKWARD, true, frame) >= 0, "memory rewind");
        inMemory.set_pause(false);
        count = 0;
        size_t memoryBytes = 0;
        for (int budget = 0; budget < 1000; ++budget) {
            inMemory.get_nextFrame(frame);
            const int written = pcm(inMemory);
            memoryBytes += written;
            if (inMemory.get_finishState() && written == 0) break;
        }
        check(count == 12 && memoryBytes >= 44100*4, "memory source plays and drains to EOF");
    }
    {
        auto retry = options;
        auto attempts = 0;
        retry.createInput = [&, create = ofe::avio::fromMemory(memory.data(), memory.size())] {
            if (++attempts == 2) throw std::runtime_error("preview source unavailable");
            return create();
        };

        auto video = FFMpeg(std::string{}, retry);
        check(video.get_videoFrame(600, true, frame) == AVERROR_EXTERNAL, "report preview failure");
        check(video.get_videoFrame(600, true, frame) >= 0, "retry preview after failure");
        check(attempts == 3, "open one reader per attempt");
    }
    const auto checkInvalidInput = [&](uint8_t* data, size_t size) {
        try { FFMpeg invalid(data, size, options); check(false, "invalid input must throw"); }
        catch (const FFMpegException& ex) {
            check(ex.inputFailed && ex.avError == AVERROR(EINVAL), "invalid memory input cause");
        }
    };
    checkInvalidInput(nullptr, memory.size());
    checkInvalidInput(memory.data(), 0);
    check(memory == original, "caller retains source data after view/player destruction");
    for (int i = 0; i < 20; ++i) {
        try { FFMpeg invalid(std::string(argv[1])+".missing", options); check(false, "invalid open must throw"); }
        catch (const FFMpegException& ex) {
            check(ex.inputFailed && ex._flag == FFMpegException_InitFailed && ex.avError == AVERROR(ENOENT), "missing input cause");
        }
        try { FFMpeg invalid(memory.data(), 1, options); check(false, "invalid memory source must throw"); }
        catch (const FFMpegException&) {}
    }
    std::cout << "PASS: original C++ core, video/filter/resampler drain, accurate seek, custom AVIO and failure cleanup (" << bytes << " bytes)\n";
}
