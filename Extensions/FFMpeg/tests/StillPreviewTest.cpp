#include "FFMpegPlayback.h"

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    for (int threads : {1, 2, 0}) {
        FFMpegOptions options;
        options.SetThreadCount(threads);
        options.flag |= FFMpegFlag_ForceNoAudio;
        FFMpeg player(std::string(argv[1]), options);
        int frames = 0;
        const auto display = [&](const unsigned char* data, int stride, int rows) {
            if (!data || stride != 64 * 4 || rows != 48) throw std::runtime_error("invalid PNG");
            ++frames;
        };
        if (player.seek(0, SeekFlags, true, display) < 0 || frames != 1) return 2;
        if (player.get_videoFrame(0, true, display) < 0 || frames != 2) return 3;

        FFMpegPlayback queued(std::string(argv[1]), options);
        if (queued.open(0, true, display) < 0 || frames != 3) return 4;
        if (queued.seek(0, SeekFlags | SeekFlag_NoGoto, true, display) < 0 || frames != 3) return 5;
        // Opening may have decoded a preview before rewinding to play the PNG.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!queued.decoder().holdingPreviewImage() && std::chrono::steady_clock::now() < deadline) {
            const int result = queued.get_nextFrame(display);
            if (result < 0 && result != AVERROR_EOF) return 6;
            std::this_thread::yield();
        }
        if (!queued.decoder().holdingPreviewImage()) return 7;
        const int before = frames;
        if (queued.open(0, true, display) < 0 || frames != before + 1) return 8;
        if (queued.get_nextFrame(display) != 0 || frames != before + 1) return 9;
    }
}
