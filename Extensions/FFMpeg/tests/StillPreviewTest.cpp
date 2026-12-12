#include "FFMpeg.h"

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
    }
}
