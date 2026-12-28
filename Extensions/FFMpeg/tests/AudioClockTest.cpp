#include "FFMpeg.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

// The runner permits access to the internal clock for this test only; production
// headers gain no test hooks. A deterministic timer avoids scheduler-dependent checks.
int64_t testTime = 1000000;
extern "C" int64_t __wrap_av_gettime_relative() { return testTime; }
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
void near(double actual, double expected, const char* message) {
    if (std::abs(actual - expected) > 1e-6) {
        std::cerr << "actual=" << actual << " expected=" << expected << '\n';
        throw std::runtime_error(message);
    }
}
int fill(FFMpeg& player, std::vector<uint8_t>& block) {
    return player.audio_fillData(block.data(), static_cast<int>(block.size()), std::memset,
        [](void* dst, const void* src, size_t count, int) { std::memcpy(dst, src, count); });
}

int main(int argc, char** argv) {
    check(argc == 2 || argc == 3, "A/V fixture and optional scenario required");
    const std::string scenario = argc == 3 ? argv[2] : "all";
    const auto run = [&](const char* name) { return scenario == "all" || scenario == name; };
    FFMpegOptions options;
    options.SetThreadCount(1);
    const int frameBytes = TARGET_CHANNEL_NUMBER * av_get_bytes_per_sample(TARGET_SAMPLE_FORMAT);
    const double bytesPerSecond = TARGET_SAMPLE_RATE * frameBytes;

#ifndef TEST_CLOCK_BASELINE
    if (run("endpoint")) {
        FFMpeg player(std::string(argv[1]), options);
        player.set_pause(false);
        // Two PCM fragments for which start + (end - start) rounds below end.
        player.reset_sync(0.003);
        player.audioOutputClock += 102.0 / TARGET_SAMPLE_RATE;
        player.audioOutputClock += 410.0 / TARGET_SAMPLE_RATE;
        player.bAudioFinish = player.bFinish = true;
        player.audioState.finishClock();
        player.anchorAudioEnd();
        testTime += 100000;
        check(player.get_audioClock() == player.audioOutputClock, "inexact PCM endpoint");
        check(player.playback_finished(), "rounded PCM endpoint blocked completion");
        near(player.get_masterClock(), 0.103, "external clock did not take over");

        player.videoClock = 0.203;
        check(!player.playback_finished(), "audio EOF cut the last picture short");
        testTime += 101000;
        check(player.playback_finished(), "last picture blocked completion");
    }

    if (run("seek-delay")) {
        auto silent = options;
        silent.flag |= FFMpegFlag_ForceNoAudio;
        FFMpeg player(std::string(argv[1]), silent);
        player.set_pause(false);
        check(player.set_videoPosition(500, AVSEEK_FLAG_BACKWARD) >= 0, "seek to 500 ms");
        testTime += 100000;
        check(player.get_syncState() == FFMpeg::SyncState::SYNC_CLOCKFASTER,
            "seek offset mistaken for frame duration");
    }

    if (run("external-pause")) {
        auto silent = options;
        silent.flag |= FFMpegFlag_ForceNoAudio;
        FFMpeg player(std::string(argv[1]), silent);
        player.set_pause(false);
        const double start = player.get_externalClock();
        testTime += 500000;
        near(player.get_externalClock(), start + 0.5, "clock advances without presentation");
        player.set_pause(true);
        testTime += 2000000;
        player.set_pause(false);
        near(player.get_externalClock(), start + 0.5, "exclude explicit pause");
        testTime += 250000;
        near(player.get_externalClock(), start + 0.75, "resume external clock");
        player.set_pause(true, false);
        testTime += 500000;
        player.set_pause(false, false);
        near(player.get_externalClock(), start + 1.25, "state-only pause preserves clock origin");
    }

    if (run("filter-retry")) {
        FFMpeg player(std::string(argv[1]), options);
        player.set_pause(false);
        std::vector<uint8_t> block(512);
        check(fill(player, block) == 512, "initial audio");
        const auto graph = player.filter_graph;
        const auto index = player.audio_buf_index;
        const auto clock = player.audioOutputClock;
        player.filters_descr = "deliberately_missing_filter";
        check(player.set_audioTempo(1.25f) < 0, "tempo must report filter failure");
        check(player.set_videoPosition(1000, AVSEEK_FLAG_BACKWARD) < 0, "seek must report filter failure");
        check(player.filter_graph == graph && player.get_audioTempo() == 1.f, "keep previous filters");
        check(player.audio_buf_index == index && player.audioOutputClock == clock, "keep buffered audio");
        for (int i = 0; i < 16; ++i) check(fill(player, block) == 512, "continue after failure");
        player.filters_descr = "";
        check(player.set_audioTempo(1.25f) == 0 && player.get_audioTempo() == 1.25f, "retry tempo");
        check(player.set_videoPosition(1000, AVSEEK_FLAG_BACKWARD) >= 0, "retry seek");
        check(fill(player, block) == 512, "audio after retry");
    }
#endif

    if (scenario == "gap") {
        // The source has packets in [0, 1) and [2, 3). Check both sides of the gap
        // in media time, allowing for the atempo window near each boundary.
        for (float tempo : {0.5f, 1.0f, 2.0f}) {
            FFMpeg player(std::string(argv[1]), options);
            player.set_audioTempo(tempo);
            player.set_pause(false);
            std::vector<uint8_t> block(frameBytes * TARGET_SAMPLE_RATE / 100); // 10 ms
            for (int pass = 0; pass < 2; ++pass) {
                if (pass) check(player.set_videoPosition(0, AVSEEK_FLAG_BACKWARD) >= 0, "rewind gap");
                for (int i = 0; i < 300 / tempo; ++i) {
                    fill(player, block);
                    const double time = i * tempo / 100.0;
                    const bool audible = std::any_of(block.begin(), block.end(), [](uint8_t x) { return x != 0; });
                    const double margin = tempo == 1.0f ? 0.01 : 0.1;
                    if (time > 1.0 + margin && time < 2.0 - margin)
                        check(!audible, "audio played inside PTS gap");
                    if ((time > 0.1 && time < 0.9) || (time > 2.1 && time < 2.9))
                        check(audible, "missing audio adjacent to PTS gap");
                }
            }
        }
    }

    if (run("buffered")) for (float tempo : {0.25f, 1.0f, 1.23f, 4.0f}) {
        for (int size : {frameBytes, 512, 4096}) {
            FFMpeg player(std::string(argv[1]), options);
            player.set_audioTempo(tempo);
            player.set_pause(false);
            std::vector<uint8_t> block(size);
            double submitted = 0;
            for (int i = 0; i < 5; ++i) {
                const int count = fill(player, block);
                check(count == size, "fixture must fill callback");
                near(player.get_audioClock(), submitted, "buffered PCM must not advance playback clock");
                submitted += count * tempo / bytesPerSecond;
                testTime += 1000000;
                near(player.get_audioClock(), submitted, "clock stops at submitted samples");
            }
        }
    }

    if (run("partial")) {
        FFMpeg player(std::string(argv[1]), options);
        player.set_pause(false);
        std::vector<uint8_t> block(1000000);
        const int count = fill(player, block);
        check(count > 0 && count < static_cast<int>(block.size()), "callback must end partially filled at EOF");
        const double end = count / bytesPerSecond;
        // EOF is already known, but the last callback is still playing at 1x.
        testTime += 10000;
        check(player.set_audioTempo(2.0f) == 0, "change tempo during final PCM");
        player.set_pause(true);
        testTime += 500000;
        near(player.get_masterClock(), 0.01, "pause during final PCM");
        player.set_pause(false);
        testTime += 10000;
        near(player.get_masterClock(), 0.02, "submitted PCM keeps its original tempo");
        testTime += 9980000;
        near(player.get_audioClock(), end, "unfilled EOF tail must not advance media clock");
        near(player.get_masterClock(), end + (10.0 - end) * 2, "late poll after audio EOF");
        check(fill(player, block) == 0, "EOF callback returns no PCM");
        testTime += 10000000;
        near(player.get_audioClock(), end, "empty callback must not advance media clock");
        near(player.get_masterClock(), end + (20.0 - end) * 2, "empty callback moved the clock origin");
    }

    if (run("tempo-pause")) {
        FFMpeg player(std::string(argv[1]), options);
        player.set_pause(false);
        std::vector<uint8_t> block(4096);
        check(fill(player, block) == 4096, "initial callback");
        testTime += 5000;
        near(player.get_audioClock(), 0.005, "initial interpolation");
        player.set_audioTempo(2.0f);
        near(player.get_audioClock(), 0.005, "tempo must not retime already submitted PCM");
        testTime += 5000;
        near(player.get_audioClock(), 0.010, "old callback retains its tempo");
        player.set_pause(true);
        testTime += 500000;
        near(player.get_audioClock(), 0.010, "pause freezes clock");
        player.set_pause(false);
        testTime += 5000;
        near(player.get_audioClock(), 0.015, "resume preserves remaining callback duration");
    }
    std::cout << "PASS: submitted-audio clock (" << scenario << ")\n";
}
