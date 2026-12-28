// API Changes
// https://github.com/FFmpeg/FFmpeg/blob/master/doc/APIchanges

// Ref: http://dranger.com/ffmpeg/ffmpeg.html
// Ref: https://github.com/leandromoreira/ffmpeg-libav-tutorial
// SafeSEH:NO

// ReSharper disable CppInconsistentNaming
// ReSharper disable CppUnusedIncludeDirective
// ReSharper disable CppClangTidyClangDiagnosticShadow
// ReSharper disable CppClangTidyClangDiagnosticReservedMacroIdentifier
// ReSharper disable CppClangTidyCppcoreguidelinesSpecialMemberFunctions

#pragma once

#pragma warning(disable : 4819)

#include <algorithm>
#include <utility>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <format>
#include <thread>
#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <functional>
#include <inttypes.h>

#include "FFMpegAVIO.h"
#include "PacketQueue.h"

#include "HoldHelper.h"
#include "ArithmeticUtilities.h"
#include "StringUtilities.h"
#include "StringConversion.h"
#include <climits>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

// FFMpeg
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

#include <libavutil/dict.h>
#include <libavutil/opt.h>
#include <libavutil/time.h>
#include <libavutil/imgutils.h>
#include <libavutil/mem.h>

#include <libswscale/swscale.h>
#include <libswresample/swresample.h>

#include <libavfilter/avfilter.h>
#include <libavfilter/buffersrc.h>
#include <libavfilter/buffersink.h>
}

// uncomment if you don't want to set in properties
//#pragma comment(lib,"avcodec.lib")
//#pragma comment(lib,"avdevice.lib")
//#pragma comment(lib,"avfilter.lib")
//#pragma comment(lib,"avformat.lib")
//#pragma comment(lib,"avutil.lib")
//#pragma comment(lib,"swresample.lib")
//#pragma comment(lib,"swscale.lib")

#include "FFMpegDefinition.h"

// ------------------------------------
// Constants
// ------------------------------------

// Audio
constexpr auto MAX_AUDIO_FRAME_SIZE = 192000;
constexpr auto AUDIO_BUFFER_SIZE = (MAX_AUDIO_FRAME_SIZE * 3) / 2;

// This object will convert data to the following format for playing
constexpr auto TARGET_CHANNEL_NUMBER = 2;
constexpr auto TARGET_SAMPLE_FORMAT = AV_SAMPLE_FMT_S16;
constexpr auto TARGET_SAMPLE_RATE = 44100;

#define AUDIO_TEMPO

#ifdef AUDIO_TEMPO
constexpr auto ATEMPO_DEFAULT = 1.0f;
// Faster than this may lose sync
constexpr auto ATEMPO_MAX = 32.0f;
#endif

// Custom IO working buffer

// Probe
constexpr auto PROBE_SIZE = 32 * 4096;

// Sync
constexpr auto AV_SYNC_THRESHOLD = 0.01;
constexpr auto AV_NOSYNC_THRESHOLD = 10.0;

// Queue size
constexpr auto MAX_AUDIOQ_SIZE = 5 * 16 * 1024;
constexpr auto MAX_VIDEOQ_SIZE = 5 * 256 * 1024;

// time base
constexpr AVRational time_base_q = { 1, AV_TIME_BASE };

// ------------------------------------
// FFMpeg Exception
// ------------------------------------
constexpr auto FFMpegException_InitFailed = -1;
constexpr auto FFMpegException_HWInitFailed = -2;
constexpr auto FFMpegException_DecodeFailed = -3;
constexpr auto FFMpegException_HWDecodeFailed = -4;
constexpr auto FFMpegException_FilterInitFailed = -5;

struct FFMpegException final :std::runtime_error {
	int _flag = 0;
    int avError = 0; // Native cause, independent of the player error category in _flag.
    bool inputFailed = false;

    static FFMpegException InputFailure(int cause = 0) {
        auto error = FFMpegException(FFMpegException_InitFailed, cause);
        error.inputFailed = true;
        return error;
    }

	static const char* GetInfo(int errorCode) {
        switch (errorCode) {
        case FFMpegException_InitFailed:
            return "Init failed";
        case FFMpegException_HWInitFailed:
            return "Init hardware decode failed";
        case FFMpegException_DecodeFailed:
            return "Decode failed";
        case FFMpegException_HWDecodeFailed:
            return "Hardware decode failed";
        case FFMpegException_FilterInitFailed:
            return "Filter init failed";
        default:
            return "Unknown error";
        }
	}

    explicit FFMpegException(int flag, int cause = 0)
        : std::runtime_error(GetInfo(flag)), _flag(flag), avError(cause) {}
};

#ifdef _DEBUG
constexpr auto FFMpegError_EOF = AVERROR_EOF;
constexpr auto FFMpegError_EAGAIN = AVERROR(EAGAIN);
constexpr auto FFMpegError_EINVAL = AVERROR(EINVAL);
constexpr auto FFMpegError_ENOMEM = AVERROR(ENOMEM);
#endif

// Defines				   
constexpr auto SeekFlag_NoGoto = 0x0001 << 16;   // Do not decode the target frame.
constexpr auto SeekFlag_NoRevert = 0x0002 << 16; // Keep the decoder after the opening frame.
constexpr auto SeekFlag_CustomMask = SeekFlag_NoGoto | SeekFlag_NoRevert;

// The sign selects the seek API. Only the magnitude contains flag bits.
constexpr bool ValidSeekFlags(int flags) { return flags != INT_MIN; }
constexpr unsigned SeekFlagBits(int flags) {
    return flags < 0 ? 0u - static_cast<unsigned>(flags) : static_cast<unsigned>(flags);
}
constexpr auto SeekFlags = AVSEEK_FLAG_BACKWARD | AVSEEK_FLAG_FRAME;
//constexpr auto SeekFlags = AVSEEK_FLAG_BYTE | AVSEEK_FLAG_FRAME;
//constexpr auto SeekFlags = AVSEEK_FLAG_ANY | AVSEEK_FLAG_FRAME;
//constexpr auto SeekFlags = AVSEEK_FLAG_FRAME;

#define VIDEO_ALPHA

#ifdef VIDEO_ALPHA
// Has alpha
constexpr auto PIXEL_FORMAT = AV_PIX_FMT_BGRA;
constexpr auto PIXEL_BYTE = 4;
#else
// No alpha
constexpr auto PIXEL_FORMAT = AV_PIX_FMT_BGR24;
constexpr auto PIXEL_BYTE = 3;
#endif

#define HW_DECODE

#ifdef HW_DECODE
// Adapter
#include "FFMpegAdapter.h"
#endif

// ------------------------------------
// FFMpeg Options
// ------------------------------------
constexpr auto FFMpegFlag_Default = 0;
constexpr auto FFMpegFlag_Disabled = 0;
constexpr auto FFMpegFlag_HWDeviceMask = 0xFFFF;

constexpr auto FFMpegFlag_MakeFlag(const auto flag) {
	return flag << 16;
}

constexpr auto FFMpegFlag_Fast = FFMpegFlag_MakeFlag(0b0000000000000001);
constexpr auto FFMpegFlag_ForceNoAudio = FFMpegFlag_MakeFlag(0b0000000000000010);
constexpr auto FFMpegFlag_CopyToTexture = FFMpegFlag_MakeFlag(0b0000000000000100);
constexpr auto FFMpegFlag_SharedHardWareDevice = FFMpegFlag_MakeFlag(0b0000000000001000);

class FFMpeg;

class FFMpegOptions {
    friend class FFMpeg;

	const AVCodec* pVideoCodec = nullptr;
	const AVCodec* pAudioCodec = nullptr;
	
	static inline bool CodecValid(const char* pCodecName, AVMediaType type, const AVCodec*& pCodec) {
		const auto pOverriderCodec = avcodec_find_decoder_by_name(pCodecName);

		if (pOverriderCodec == nullptr) {
			return false;
		}

		const auto bValid = av_codec_is_decoder(pOverriderCodec) != 0
			&& pOverriderCodec->type == type;

		if(bValid) {
			pCodec = pOverriderCodec;
		}

		return bValid;
	}

	inline bool VideoCodecValid() {
		return CodecValid(videoCodecName.c_str(), AVMEDIA_TYPE_VIDEO, pVideoCodec);
	}

	inline bool AudioCodecValid() {	
		return CodecValid(audioCodecName.c_str(), AVMEDIA_TYPE_AUDIO, pAudioCodec);
	}

public:
	uint32_t flag = FFMpegFlag_Default;
	std::string videoCodecName;
	std::string audioCodecName;
    int threadCount = 0;
    AVPixelFormat outputFormat = PIXEL_FORMAT;
    std::shared_ptr<const FFMpegDevice> device;
    // Separate from seek interrupts. A superseded open stays cancelled across retries.
    std::shared_ptr<std::atomic_bool> cancelOpen;

	ofe::avio::Factory createInput;
    // Copied with decoder retries. Each playback or preview open consumes its own dictionary.
    std::map<std::string, std::string> demuxerOptions;
	FFMpegOptions() = default;

    bool UsesHardware() const {
        return (flag & (FFMpegFlag_HWDeviceMask | FFMpegFlag_CopyToTexture)) != 0;
    }

    // Advance only this open attempt, leaving the object's preferences intact.
    bool TryNextDecoder() {
        if (UsesHardware()) {
            flag &= ~(FFMpegFlag_HWDeviceMask | FFMpegFlag_CopyToTexture | FFMpegFlag_SharedHardWareDevice);
            return true;
        }

        if (NoOverride()) return false;

        ResetOverride();
        return true;
    }

	inline void ResetOverride() {
		videoCodecName.clear();
		audioCodecName.clear();
	}

	inline bool NoOverride() const {
		return videoCodecName.empty() && audioCodecName.empty();
	}

    inline static int GetValidThreadCount(int thread) {
        const auto concurrency = static_cast<int>(std::thread::hardware_concurrency());
        thread = std::abs(thread);      // protect for minus
        return thread > concurrency ? concurrency : thread;
    }

    inline void SetThreadCount(int thread) {
        threadCount = GetValidThreadCount(thread);
    }
};

class FFMpeg {
#pragma region type
#ifdef HW_DECODE
    // convert texture
    using TextureConverter = void(FFMpeg::*)(AVCodecContext* pCodecContext,
        AVFrame* pFrame, const FrameDataCallBack& callBack);
#endif
#pragma endregion

#pragma region value
#pragma region control
	std::atomic_bool bExit{false};

	bool bLoop = false;
	bool bPause = true;	// used in audio

	std::atomic_bool bReadFinish{false};
	bool bVideoFinish = false;
	bool bAudioFinish = false;

    enum class Input : uint8_t { read, retry, flush, drain };
    Input videoInput = Input::read;
    Input audioInput = Input::read;

	bool bFinish = false;

#ifdef _CONSOLE
	bool bJumped = false;
#endif

	static constexpr int maxVolume = 128;
	int volume = maxVolume;

	double videoPts = 0;
	double audioPts = 0;

	double audioClock = 0;
	double videoClock = 0;

	double frameLastPts = 0;
	double frameLastDelay = 40e-3;

    enum class SyncState :std::uint8_t {
		SYNC_VIDEOFASTER,
		SYNC_CLOCKFASTER,
		SYNC_SYNC,
	};

    struct FrameSeek {
        bool preview;
        double pts = 0;
        double clock = 0;
    };
    FrameSeek* frameSeek = nullptr;
    uint64_t seekGeneration = 0;

#pragma endregion

#pragma region FFMpeg
	FFMpegOptions options;

	bool bNoAudio = false;
	bool bForceNoAudio = false;

    ofe::avio::Context playbackIO{nullptr, nullptr};
    ofe::avio::Context previewIO{nullptr, nullptr};
    const uint8_t* borrowedMemory = nullptr;

	AVFormatContext* pFormatContext = nullptr;
	AVFormatContext* pSeekFormatContext = nullptr;

#ifdef HW_DECODE
	// auto fall back to CPU decode if init hardware failed
	bool bHWDecode = false;
	// software frame retrieved from GPU
	AVFrame* pSWFrame = nullptr;

	AVBufferRef* hw_device_ctx = nullptr;
	AVHWDeviceType hw_type = AV_HWDEVICE_TYPE_NONE;
	AVPixelFormat hw_pix_fmt= AV_PIX_FMT_NONE;

    bool bSharedHardWareDevice = false;
    inline static std::mutex sharedDeviceMutex;
    inline static std::map<AVHWDeviceType, AVBufferRef*> sharedHardwareDevice;

private:
    // copy hardware decode result to texture
    bool bCopyToTexture = false;
    std::unique_ptr<FFMpegAdapter> pAdapter = nullptr;

#endif //  HW_DECODE

#ifdef AUDIO_TEMPO
	// only used when updating the following context
	AVFilterGraph* filter_graph = nullptr;
	const char* filters_descr = "";

	// used in decodeing
	AVFilterContext* buffersrc_ctx = nullptr;
	AVFilterContext* buffersink_ctx = nullptr;

	AVFrame* pAFilterFrame = nullptr;
#endif //  AUDIO_TEMPO

	float atempo = ATEMPO_DEFAULT;
    double externalPosition = 0.0;
    double externalTimer = 0.0;

	const AVCodec* pVCodec = nullptr;
	AVCodecParameters* pVCodecParameters = nullptr;

	const AVCodec* pACodec = nullptr;
	AVCodecParameters* pACodecParameters = nullptr;

	int video_stream_index = -1;
	int audio_stream_index = -1;

	AVCodecContext* pVCodecContext = nullptr;
	AVCodecContext* pVGetCodecContext = nullptr;
	AVCodecContext* pACodecContext = nullptr;

    AVCodecCtxOpaque VCodecCtxQpaque = {};
    AVCodecCtxOpaque VGetCodecCtxQpaque = {};

	AVFrame* pVFrame = nullptr;
	AVFrame* pAFrame = nullptr;

	// refered to last valid pVFrame
	AVFrame* pVLastFrame = nullptr;	

	AVPacket* pPacket = nullptr;

	std::mutex queueLock;

	PacketQueue audioQueue;
	PacketQueue videoQueue;

	AVPacket* pVPacket = nullptr;
	AVPacket* pAPacket = nullptr;

	SwsContext* swsContext = nullptr;

	bool bUpdateSwr = true;
    class AudioDecodeState {
        enum class Clock { Initial, CountingSamples, Anchored, Ended };
        enum class Seek { Time, AwaitingBytePts, ByteAnchored };

        Clock clock = Clock::Initial;
        Seek seek = Seek::Time;
        double target = 0;
        double bufferedSeconds = 0;
        bool draining = false;

        void resetClock() {
            clock = Clock::Initial;
            bufferedSeconds = 0;
        }

    public:
        void resetForTimeSeek(double seconds) {
            resetClock();
            seek = Seek::Time;
            target = seconds;
        }

        void resetForByteSeek() {
            resetClock();
            seek = Seek::AwaitingBytePts;
            target = 0; // Provisional until the first main-stream PTS.
        }

        // Either main stream may establish the byte seek position first.
        bool awaitingSeekPts() const { return seek == Seek::AwaitingBytePts; }
        bool anchorByteSeek() {
            if (!awaitingSeekPts()) return false;
            seek = Seek::ByteAnchored;
            return true;
        }

        // The external clock takes over only after the last submitted PCM has played.
        bool clockEnded() const { return clock == Clock::Ended; }
        void finishClock() { clock = Clock::Ended; }

        // Return true only when the first timestamped audio frame arrives.
        bool observeInput(const AVFrame& frame, AVRational timeBase, double origin, double& pts) {
            if (clock == Clock::Anchored) return false;
            if (clockEnded()) return false;
            if (frame.best_effort_timestamp == AV_NOPTS_VALUE) {
                if (clock == Clock::Initial) pts = target;
                clock = Clock::CountingSamples;
                bufferedSeconds += static_cast<double>(frame.nb_samples) / frame.sample_rate;
                return false;
            }

            // Earlier untimestamped input may still be in the filter or resampler.
            pts = frame.best_effort_timestamp * av_q2d(timeBase) - origin - bufferedSeconds;
            clock = Clock::Anchored;
            return true;
        }

        void accountOutput(double seconds) {
            if (clock == Clock::CountingSamples) bufferedSeconds -= seconds;
        }

        int prerollSamples(double pts, double step, int samples) const {
            if (seek != Seek::Time || pts >= target) return 0;
            return static_cast<int>(Range(std::ceil((target - pts) / step),
                0.0, static_cast<double>(samples)));
        }

        // A tempo change can rebuild the filter without seeking.
        bool filterDraining() const { return draining; }
        void beginFilterDrain() { draining = true; }
        void filterRebuilt() { draining = false; }
    };
    AudioDecodeState audioState;
	SwrContext* swrContext = nullptr;
	AVChannelLayout targetChannelLayout = {};

	AVStream* pVideoStream = nullptr;
	AVStream* pAudioStream = nullptr;

	AVDictionary* pVOptionsDict = nullptr;
	AVDictionary* pAOptionsDict = nullptr;

	AVRational rational = { };
	double decimalRational = 0;

	double totalTime = 0;
	int64_t totalTimeInMs = 0;
	int64_t totalDuration = 0;
    double timelineOriginSeconds = 0.0;

    std::atomic_bool interruptVideo{false};
    std::atomic_bool audioPreroll{false};


    int64_t frameCount = 0;
    int64_t frameNumAtSeek = 0;
    bool previewFromStart = true;
    bool heldPreviewImage = false;

	// buffer for format conversion
	std::vector<uint8_t> convertedFrameBuffer;

#pragma endregion

#pragma region Audio
	const int pcmFrameBytes = TARGET_CHANNEL_NUMBER * av_get_bytes_per_sample(TARGET_SAMPLE_FORMAT);
	double pcmFrameDuration() const { return static_cast<double>(atempo) / TARGET_SAMPLE_RATE; }

	// buffer that holds PCM audio data
	std::vector<uint8_t> audio_buf;
	// decoded audio data length
	unsigned int audio_buf_size = 0;
	// total audio data write into stream
	unsigned int audio_buf_index = 0;

	double audioCallbackStartPts = 0;
    double audioOutputClock = 0;
    float audioCallbackTempo = ATEMPO_DEFAULT;
	double audioCallbackStartTimer = 0;

    mutable std::mutex audioLock;

#pragma endregion

#pragma endregion

	// ------------------------------------
	// General
	// ------------------------------------

	static inline std::wstring getErrorStr(const int errnum) {
		const auto buf = new char[AV_ERROR_MAX_STRING_SIZE];

		av_make_error_string(buf, AV_ERROR_MAX_STRING_SIZE, errnum);

		auto result = to_wide_string(buf);

		delete[] buf;

		return result;
	}

	// ------------------------------------
	// Init
	// ------------------------------------

#ifdef HW_DECODE
	static inline std::vector<AVHWDeviceType> hw_getDeviceType() {
		auto type = AV_HWDEVICE_TYPE_NONE;

		std::vector<AVHWDeviceType> types;

		while ((type = av_hwdevice_iterate_types(type)) != AV_HWDEVICE_TYPE_NONE) {
			[[maybe_unused]] auto pName = av_hwdevice_get_type_name(type);

			// valid
			types.emplace_back(type);
		}

		if (types.empty()) {
			types.emplace_back(AV_HWDEVICE_TYPE_NONE);
		}

		return types;
	}

	static inline AVPixelFormat hw_getPixelFormat(const AVCodec* pCodec, const AVHWDeviceType type) {
		for (int i = 0;; i++) {
			const AVCodecHWConfig* config = avcodec_get_hw_config(pCodec, i);
			if (!config) {
				// Decoder does not support device type
				return AV_PIX_FMT_NONE;
			}

			if (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX &&
				config->device_type == type) {
				return config->pix_fmt;
			}
		}
	}

    inline AVHWDeviceContext* hw_getDeviceContext() {
        if (hw_device_ctx == nullptr) { return nullptr; }
        return (AVHWDeviceContext*)hw_device_ctx->data;
    }

public:
    inline static void hw_initSharedHardwareDevice() {
        std::lock_guard guard(sharedDeviceMutex);
        // do nothing: it's better to get paired
        sharedHardwareDevice = {};
    }

    inline static void hw_releaseSharedHardwareDevice() {
        std::lock_guard guard(sharedDeviceMutex);
        // release all context
        for (auto& [deviceType, pDeviceContext] : sharedHardwareDevice) {
            av_buffer_unref(&pDeviceContext);
            auto p = pDeviceContext;
        }

        sharedHardwareDevice.clear();
    }

private:
    const FFMpegDevice& decoderDevice() const {
        static const FFMpegDevice standard;
        return options.device ? *options.device : standard;
    }

    // update hardware device context to hw_device_ctx
    inline int hw_updateDeviceContext(const AVHWDeviceType type) {
        // The independent preview decoder shares this player's device.
        if (hw_device_ctx) return 0;

        const auto& device = decoderDevice();
        const bool share = bSharedHardWareDevice && device.Shareable();
        std::unique_lock guard(sharedDeviceMutex, std::defer_lock);
        if (share) {
            guard.lock();
            const auto it = sharedHardwareDevice.find(type);
            if (it != sharedHardwareDevice.end()) {
                hw_device_ctx = av_buffer_ref(it->second);
                return hw_device_ctx ? 0 : AVERROR(ENOMEM);
            }
        }

        const int ret = device.Create(&hw_device_ctx, type);
        if (ret < 0) return ret;
        if (!hw_getDeviceContext()) return AVERROR(EINVAL);

        if (share) {
            auto* shared = av_buffer_ref(hw_device_ctx);
            if (!shared) return AVERROR(ENOMEM);
            sharedHardwareDevice[type] = shared;
        }
        return 0;
    }

    inline int hw_initDecoderDeviceContext(AVCodecContext* pCodecContext, const AVHWDeviceType type) {
        const int ret = hw_updateDeviceContext(type);
        if (ret < 0) return ret;

        pCodecContext->hw_device_ctx = av_buffer_ref(hw_device_ctx);
        if (!pCodecContext->hw_device_ctx) return AVERROR(ENOMEM);
        return decoderDevice().ConfigureDecoder(pCodecContext);
	}
#endif

    inline int init_swrContext(const AVChannelLayout* in_ch_layout, const AVSampleFormat in_sample_fmt, const int in_sample_rate) {
		const auto ret = swr_alloc_set_opts2(&swrContext,
			&targetChannelLayout, TARGET_SAMPLE_FORMAT, TARGET_SAMPLE_RATE,
			in_ch_layout, in_sample_fmt, in_sample_rate,
			0, nullptr);

        if (ret < 0) return ret;
        if (!swrContext) return AVERROR(ENOMEM);
        if (const int result = swr_init(swrContext); result < 0) {
            swr_free(&swrContext);
            return result;
        }
        bUpdateSwr = false;
        return 0;
	}

#ifdef AUDIO_TEMPO
    // Build under audioLock. Keep the live graph until configuration and seek succeed.
    struct PendingAudioFilters {
        AVFilterGraph* graph = nullptr;
        AVFilterContext* source = nullptr;
        AVFilterContext* sink = nullptr;
        AVFilterInOut* inputs = nullptr;
        AVFilterInOut* outputs = nullptr;

        PendingAudioFilters() = default;
        PendingAudioFilters(const PendingAudioFilters&) = delete;
        PendingAudioFilters& operator=(const PendingAudioFilters&) = delete;
        ~PendingAudioFilters() {
            avfilter_inout_free(&inputs);
            avfilter_inout_free(&outputs);
            avfilter_graph_free(&graph);
        }
    };

    int prepareAudioFilters(PendingAudioFilters& next, float tempo) try {
        // Repair gaps before atempo builds a continuous sample timeline.
        // Leave the initial offset to audio_fillData, including after a seek.
        std::string filters = "aresample=async=1:min_hard_comp=0.001";
        while (tempo > 2.0f) {
            filters += ",atempo=2.0";
            tempo /= 2;
        }
        while (tempo < 0.5f) {
            filters += ",atempo=0.5";
            tempo *= 2;
        }
        // Even at unity atempo can overlap the edges of a silent interval.
        if (tempo != 1.0f) filters += std::format(",atempo={}", tempo);
        if (strlen(filters_descr) != 0) filters += std::format(",{}", filters_descr);

        const auto* src = avfilter_get_by_name("abuffer");
        const auto* sink = avfilter_get_by_name("abuffersink");
        if (!src || !sink) return AVERROR_FILTER_NOT_FOUND;

        auto& layout = pACodecContext->ch_layout;
        if (layout.order == AV_CHANNEL_ORDER_UNSPEC)
            av_channel_layout_default(&layout, layout.nb_channels);
        char description[128]{};
        int ret = av_channel_layout_describe(&layout, description, sizeof(description));
        if (ret < 0) return ret;
        if (ret >= static_cast<int>(sizeof(description))) return AVERROR(ENOSPC);
        const auto* format = av_get_sample_fmt_name(pACodecContext->sample_fmt);
        if (!format) return AVERROR(EINVAL);
        const auto base = pAudioStream->time_base;
        const auto args = std::format("time_base={}/{}:sample_rate={}:sample_fmt={}:channel_layout={}",
            base.num, base.den, pACodecContext->sample_rate, format, description);

        next.graph = avfilter_graph_alloc();
        next.inputs = avfilter_inout_alloc();
        next.outputs = avfilter_inout_alloc();
        if (!next.graph || !next.inputs || !next.outputs) return AVERROR(ENOMEM);
        ret = avfilter_graph_create_filter(&next.source, src, "in", args.c_str(), nullptr, next.graph);
        if (ret < 0) return ret;
        ret = avfilter_graph_create_filter(&next.sink, sink, "out", nullptr, nullptr, next.graph);
        if (ret < 0) return ret;

        next.outputs->name = av_strdup("in");
        next.outputs->filter_ctx = next.source;
        next.inputs->name = av_strdup("out");
        next.inputs->filter_ctx = next.sink;
        if (!next.outputs->name || !next.inputs->name) return AVERROR(ENOMEM);
        ret = avfilter_graph_parse_ptr(next.graph, filters.c_str(), &next.inputs, &next.outputs, nullptr);
        if (ret < 0) return ret;
        return avfilter_graph_config(next.graph, nullptr);
    } catch (const std::bad_alloc&) {
        return AVERROR(ENOMEM);
    }

    void installAudioFilters(PendingAudioFilters& next) {
        std::swap(filter_graph, next.graph);
        buffersrc_ctx = next.source;
        buffersink_ctx = next.sink;
        bUpdateSwr = true;
        audioState.filterRebuilt();
        audio_buf_size = audio_buf_index = 0;
        swr_free(&swrContext);
    }
#endif //  AUDIO_TEMPO

    int openFormatInput(AVFormatContext** format, const char* url, const AVInputFormat* fmt) const {
        if (options.demuxerOptions.empty()) return avformat_open_input(format, url, fmt, nullptr);

        AVDictionary* settings = nullptr;
        for (const auto& [key, value] : options.demuxerOptions) {
            const int result = av_dict_set(&settings, key.c_str(), value.c_str(), 0);
            if (result < 0) {
                av_dict_free(&settings);
                // Match avformat_open_input's ownership contract on failure.
                avformat_free_context(*format);
                *format = nullptr;
                return result;
            }
        }
        const int result = avformat_open_input(format, url, fmt, &settings);
        av_dict_free(&settings); // Unconsumed options belong to the caller.
        return result;
    }

    // from file
    inline int init_formatContext(AVFormatContext** ppFormatContext, const char* pFilePath,
		const AVInputFormat* fmt = nullptr) {
		*ppFormatContext = avformat_alloc_context();
        if (!*ppFormatContext) return AVERROR(ENOMEM);

        (*ppFormatContext)->interrupt_callback = { [](void* opaque) -> int {
            const auto& player = *static_cast<FFMpeg*>(opaque);
            return player.interruptVideo.load() ||
                   (player.options.cancelOpen && player.options.cancelOpen->load());
        }, this };

        return openFormatInput(ppFormatContext, pFilePath, fmt);
	}

    int init_formatContext(AVFormatContext** format, ofe::avio::Context& owner,
        const AVInputFormat* fmt = nullptr) {
        auto io = ofe::avio::Context{nullptr, nullptr};
        const auto result = ofe::avio::open(options.createInput, io);
        if (result < 0) return result;

        *format = avformat_alloc_context();
        if (!*format) return AVERROR(ENOMEM);

        (*format)->pb = io.get();
        (*format)->flags |= AVFMT_FLAG_CUSTOM_IO;

        // With no format hint avformat probes through the custom IO.
        const auto status = openFormatInput(format, nullptr, fmt);
        if (status >= 0) owner = std::move(io);

        return status;
    }

    // FFmpeg may register a hardware-only decoder before a software decoder.
    static const AVCodec* findSoftwareDecoder(AVCodecID id) {
        const auto* preferred = avcodec_find_decoder(id);
        if (!preferred || !(preferred->capabilities & AV_CODEC_CAP_HARDWARE)) return preferred;

        void* it = nullptr;
        while (const auto* codec = av_codec_iterate(&it)) {
            if (codec->id != id || !av_codec_is_decoder(codec)) continue;
            if (codec->capabilities & (AV_CODEC_CAP_HARDWARE | AV_CODEC_CAP_EXPERIMENTAL)) continue;
            return codec;
        }
        return nullptr;
    }

	// init the given AVCodecContext by pVCodec, which must be valid before calling this
    inline int init_videoCodecContext(AVCodecContext** ppVCodecContext, AVCodecCtxOpaque* pOpaque = nullptr) {
		*ppVCodecContext = avcodec_alloc_context3(pVCodec);
        if (!*ppVCodecContext) return AVERROR(ENOMEM);
        if (const int ret = avcodec_parameters_to_context(*ppVCodecContext, pVCodecParameters); ret < 0)
            return ret;

        (*ppVCodecContext)->opaque = pOpaque;
        (*ppVCodecContext)->thread_count = options.threadCount;
		if (options.flag & FFMpegFlag_Fast) {
			(*ppVCodecContext)->flags2 |= AV_CODEC_FLAG2_FAST;
		}

#ifdef HW_DECODE
		if (bHWDecode) {
			//(*ppVCodecContext)->extra_hw_frames = 4;
			(*ppVCodecContext)->get_format = [] (AVCodecContext* ctx, const enum AVPixelFormat* pix_fmts)->AVPixelFormat {
                const auto pOpaque = (AVCodecCtxOpaque*)ctx->opaque;
                const auto hw_pix_fmt = pOpaque->hw_pix_fmt;

				for (const enum AVPixelFormat* p = pix_fmts; *p != -1; p++) {
					if (*p == hw_pix_fmt) {
						return *p;
					}
				}

				//fprintf(stderr, "Failed to get HW surface format.\n");
				return AV_PIX_FMT_NONE;
				};

            if (const int ret = hw_initDecoderDeviceContext(*ppVCodecContext, hw_type); ret < 0)
                return ret;
		}
#endif

        return avcodec_open2(*ppVCodecContext, pVCodec, nullptr);
	}

    inline int init_streamInfo() {
        pFormatContext->probesize = PROBE_SIZE;

        const int ret = avformat_find_stream_info(pFormatContext, nullptr);
        if (ret < 0) return ret;

        timelineOriginSeconds = pFormatContext->start_time == AV_NOPTS_VALUE ? 0.0
            : pFormatContext->start_time / static_cast<double>(AV_TIME_BASE);

        video_stream_index = av_find_best_stream(pFormatContext, AVMEDIA_TYPE_VIDEO, -1, -1, &pVCodec, 0);
        return video_stream_index < 0 ? video_stream_index : 0;
    }

	// init FFMpeg
	inline int init_general() {
#pragma region FFMpegInit
		//---------------------
		// Video
		//---------------------

		// init video codec
		pVideoStream = pFormatContext->streams[video_stream_index];
		pVCodecParameters = pVideoStream->codecpar;
		
        const bool overrideCodec = options.VideoCodecValid();
        if (overrideCodec) pVCodec = options.pVideoCodec;
        const AVCodec* const originalCodec = pVCodec;

#ifdef HW_DECODE
        hw_type = static_cast<AVHWDeviceType>(options.flag & FFMpegFlag_HWDeviceMask);
		bHWDecode = hw_type != AV_HWDEVICE_TYPE_NONE;

        if (bHWDecode) {
            if (!overrideCodec) pVCodec = decoderDevice().SelectDecoder(pVCodec, hw_type);
            if (!pVCodec) return AVERROR_DECODER_NOT_FOUND;
            hw_pix_fmt = hw_getPixelFormat(pVCodec, hw_type);

            if (hw_pix_fmt == AV_PIX_FMT_NONE) {
                // A different device cannot reuse the previous platform's decoder.
                pVCodec = originalCodec;
                // enum types to get a valid device
                const auto hw_types = hw_getDeviceType();

                for (const auto& type : hw_types) {
                    const auto fmt = hw_getPixelFormat(pVCodec, type);

                    if (fmt != AV_PIX_FMT_NONE) {
                        hw_type = type;
                        hw_pix_fmt = fmt;

                        break;
                    }
                }

                if (hw_pix_fmt == AV_PIX_FMT_NONE) {
                    hw_type = AV_HWDEVICE_TYPE_NONE;
                    bHWDecode = false;
                }
            }

            VCodecCtxQpaque.hw_pix_fmt = bHWDecode ? hw_pix_fmt : AV_PIX_FMT_NONE;
		}

        // Hardware decode state and type will be change in previous block
        if (bHWDecode) {
            bSharedHardWareDevice = options.flag & FFMpegFlag_SharedHardWareDevice;      
            bCopyToTexture = (options.flag & FFMpegFlag_CopyToTexture)
                && FFMpegAdapterSupport(hw_type);
        }
#endif

        if (!bHWDecode && !overrideCodec && (pVCodec->capabilities & AV_CODEC_CAP_HARDWARE)) {
            pVCodec = findSoftwareDecoder(pVCodecParameters->codec_id);
            if (!pVCodec) return AVERROR_DECODER_NOT_FOUND;
        }

        if (const int ret = init_videoCodecContext(&pVCodecContext, &VCodecCtxQpaque); ret < 0) {
            if (!bHWDecode) return ret;
            avcodec_free_context(&pVCodecContext);
            av_buffer_unref(&hw_device_ctx);
            bHWDecode = bCopyToTexture = false;
            hw_type = AV_HWDEVICE_TYPE_NONE;
            hw_pix_fmt = VCodecCtxQpaque.hw_pix_fmt = AV_PIX_FMT_NONE;
            // Keep an explicit software decoder. Never retry a hardware-only codec as software.
            pVCodec = originalCodec;
            if (pVCodec->capabilities & AV_CODEC_CAP_HARDWARE) {
                pVCodec = findSoftwareDecoder(pVCodecParameters->codec_id);
                if (!pVCodec) return AVERROR_DECODER_NOT_FOUND;
            }

            if (const int retry = init_videoCodecContext(&pVCodecContext, &VCodecCtxQpaque); retry < 0)
                return retry;
        }

        pAdapter = FFMpegAdapterFactory(hw_type, hw_getDeviceContext());
        VCodecCtxQpaque.hTextureCtx = pAdapter->AllocContext();

		//---------------------
		// Audio
		//---------------------
		
		if (options.flag & FFMpegFlag_ForceNoAudio) {
			bForceNoAudio = true;
		}

		// init audio codec
		if (!bForceNoAudio) {
			audio_stream_index = av_find_best_stream(pFormatContext, AVMEDIA_TYPE_AUDIO, -1, -1, &pACodec, 0);
		}

		if (audio_stream_index < 0) {
			bNoAudio = true;
		}

		if (!bNoAudio) {
			pAudioStream = pFormatContext->streams[audio_stream_index];
			pACodecParameters = pAudioStream->codecpar;

			if (options.AudioCodecValid()) {
				pACodec = options.pAudioCodec;
			}

			pACodecContext = avcodec_alloc_context3(pACodec);
            if (!pACodecContext) return AVERROR(ENOMEM);
            if (const int ret = avcodec_parameters_to_context(pACodecContext, pACodecParameters); ret < 0)
                return ret;
            if (const int ret = avcodec_open2(pACodecContext, pACodec, nullptr); ret < 0)
                return ret;
		}		

		// init others
		pVFrame = av_frame_alloc();
		if (!pVFrame) { return AVERROR(ENOMEM); }

		pAFrame = av_frame_alloc();
		if (!pAFrame) { return AVERROR(ENOMEM); }

		pVLastFrame = av_frame_alloc();
		if (!pVLastFrame) { return AVERROR(ENOMEM); }

#ifdef AUDIO_TEMPO
		pAFilterFrame = av_frame_alloc();
		if (!pAFilterFrame) { return AVERROR(ENOMEM); }
#endif //  AUDIO_TEMPO

#ifdef HW_DECODE
		if (bHWDecode) {
			pSWFrame = av_frame_alloc();
			if (!pSWFrame) { return AVERROR(ENOMEM); }
		}
#endif // HW_DECODE

		pPacket = av_packet_alloc();
		if (!pPacket) { return AVERROR(ENOMEM); }

		pVPacket = av_packet_alloc();
		if (!pVPacket) { return AVERROR(ENOMEM); }

		pAPacket = av_packet_alloc();
		if (!pAPacket) { return AVERROR(ENOMEM); }

		// https://www.appsloveworld.com/cplus/100/107/finding-duration-number-of-frames-of-webm-using-ffmpeg-libavformat
		if (pVideoStream->duration != AV_NOPTS_VALUE) {
			totalDuration = pVideoStream->duration;
			rational = pVideoStream->time_base;
		}
		else if (pFormatContext->duration != AV_NOPTS_VALUE) {
			totalDuration = pFormatContext->duration;
			rational = time_base_q;
		}
		else {
			totalDuration = INT64_MAX;
			rational = { 1,1000 };
		}

		decimalRational = static_cast<double>(rational.num) / rational.den;
		totalTime = static_cast<double>(totalDuration) * decimalRational;
		totalTimeInMs = totalDuration == INT64_MAX
						? totalDuration
						: static_cast<int64_t>(round(totalTime * 1000));

        frameCount = pVideoStream->nb_frames;
        if (frameCount == 0 && totalDuration != INT64_MAX
            && pVideoStream->avg_frame_rate.num != 0 && pVideoStream->avg_frame_rate.den != 0) {
            frameCount = static_cast<int64_t>(totalTime * av_q2d(pVideoStream->avg_frame_rate));
        }
#pragma endregion

#pragma region AudioInit	
		if (!bNoAudio) {
			audio_buf.resize(AUDIO_BUFFER_SIZE);

            av_channel_layout_default(&targetChannelLayout, TARGET_CHANNEL_NUMBER);
		}
#pragma endregion

		return 0;
	}

	// ------------------------------------
	// Seek
	// ------------------------------------

    inline int64_t get_protectedTimeStamp(const int64_t ms, const int flags = SeekFlags) const {
        if (SeekFlagBits(flags) & AVSEEK_FLAG_BYTE) return ms;

        // Both playback and preview use the original timeline, including for legacy FRAME seeks.
        const auto position = Range(ms, static_cast<int64_t>(0), totalTimeInMs);
        const auto offset = av_rescale_q(position, AVRational{1, 1000}, time_base_q);
        const auto origin = pFormatContext->start_time == AV_NOPTS_VALUE ? 0 : pFormatContext->start_time;
        if (offset < 0 || origin > INT64_MAX - offset) return AV_NOPTS_VALUE;

        return av_rescale_q_rnd(origin + offset, time_base_q, pVideoStream->time_base, AV_ROUND_ZERO);
    }

	inline int seekFrame(AVFormatContext* pFormatContext, const int stream_index, const int64_t ms = 0, const int flags = SeekFlags) const {
        if (!ValidSeekFlags(flags)) return AVERROR(EINVAL);
        const int nativeFlags = static_cast<int>(SeekFlagBits(flags) & ~SeekFlag_CustomMask);
        const auto target = get_protectedTimeStamp(ms, nativeFlags);
        if (target == AV_NOPTS_VALUE && !(nativeFlags & AVSEEK_FLAG_BYTE)) return AVERROR(ERANGE);
        if (flags < 0)
            return avformat_seek_file(pFormatContext, stream_index, target, target, target, nativeFlags);
        return av_seek_frame(pFormatContext, stream_index, target, nativeFlags);
	}

	// forward to next valid frame
	// if the main AVFormatContext is used, you should use audio lock
	// as audio thread will affect it when filling queue
	inline int forwardFrame(AVFormatContext* pFormatContext, AVCodecContext* pCodecContext,
		 double targetPts, const FrameDataCallBack& callBack, bool bAccurateSeek = true) {
		// temp frames used in seeking
		struct TempFrame {
			bool bValid = false;

			AVPacket* pPacket = nullptr;
			AVFrame* pFrame = nullptr;
			AVFrame* pLastFrame = nullptr;

			explicit TempFrame(bool preview) {
				if (preview) {
					pPacket = av_packet_alloc();
					if (!pPacket) { return; }
				}

				pFrame = av_frame_alloc();
				if (!pFrame) { return; }

				pLastFrame = av_frame_alloc();
				if (!pLastFrame) { return; }

				bValid = true;
			}

			~TempFrame() {
				av_frame_free(&pLastFrame);
				av_frame_free(&pFrame);
				av_packet_free(&pPacket);
			}
		};

        // Preview decoding uses scratch clocks. Never roll back live playback on return.
        FrameSeek seek{ pFormatContext == pSeekFormatContext };
        const TempFrame frames{ seek.preview };
        if (!frames.bValid) return AVERROR(ENOMEM);

        const auto holdSeek = HoldHelper{ &frameSeek };
        frameSeek = &seek;
        const auto& clock = frameSeek->preview ? frameSeek->clock : videoClock;

        int response = 0;
        // A main seek can finish with a rejected packet or delayed frames still pending.
        // Keep that input with the playback decoder. Independent previews use local storage.
        Input previewInput = Input::read;
        auto& input = seek.preview ? previewInput : videoInput;
        auto* packet = seek.preview ? frames.pPacket : pVPacket;
        for (;;) {
            if (input == Input::read) {
                response = av_read_frame(pFormatContext, packet);
                if (response == AVERROR_EOF) {
                    if (!seek.preview) finishInput();
                    input = Input::flush;
                } else if (response < 0) return response;
            }

            if (input != Input::read || packet->stream_index == video_stream_index) {
                response = decode_packet(input, pCodecContext, packet, frames.pFrame,
                    frames.pLastFrame, &FFMpeg::decode_vpacket);
                if (response == AVERROR(EAGAIN) && input == Input::read) continue;
                if (response < 0) return response;
                // Match queued opening: the next frame owns the end boundary.
                if (bAccurateSeek && (clock < targetPts || NearlyEqualDBL(clock, targetPts))) continue;
                break;
            }

            av_packet_unref(packet);
		}

        frameSeek = nullptr; // Callbacks can seek or decode another frame.
        return convert_frame(pCodecContext, frames.pLastFrame, callBack);
	}

	// ------------------------------------
	// Decode
	// ------------------------------------

	inline int fill_decode(const std::function<int()>& decode) {
		do {
			int response = decode();

			if (response == QUEUE_WAITING) {
				const int read = fill_queueonce();
				if (read < 0 && read != AVERROR_EOF) return read;
				continue;
			}

			if (response == AVERROR(EAGAIN)) {
				continue;
			}

			return response;
		} while (true);
	}

    void finishInput() {
        bReadFinish = true;
        videoQueue.finish();
        audioQueue.finish();
    }

	inline int fill_queueonce() {
		std::lock_guard lockHelper(queueLock);
		const auto response = av_read_frame(pFormatContext, pPacket);

        if (response == AVERROR_EOF) finishInput();

		if (response < 0) {
			av_packet_unref(pPacket);
			return response;
		}

		do {
			if (pPacket->stream_index == video_stream_index) {
				videoQueue.put(pPacket);
				break;
			}

			if (pPacket->stream_index == audio_stream_index) {
				audioQueue.put(pPacket);
				break;
			}

			av_packet_unref(pPacket);
		} while (false);

		return response;
	}

    inline void gpu_flush() {
        pAdapter->gpu_flush();
    }

public:
    inline void gpu_wait() {
        pAdapter->gpu_wait();
    }

    inline void gpu_flushAndWait(AVCodecContext* pCtx) {
        gpu_flush();
        gpu_wait();
    }

private:
    // shouldn't call this by audio codec
    inline void gpu_flushCodecAndWait(AVCodecContext* pVCodecContext) {
        // ensure any ongoing GPU operations complete before invalidating codec buffers.
        gpu_flushAndWait(pVCodecContext);
        // clears the internal FFmpeg decoder state and ensures old frames won't 
        // interfere with the new stream position.
        avcodec_flush_buffers(pVCodecContext);
        
        // Optional
        // this may be necessary if your pipeline requires additional synchronization
        // but often the first flush is sufficient.
        //gpu_flushAndWait(pVCodecContext);
    }

    // convert hardware frame to bitmap frame, aka copy data from GPU to CPU
    // callback is not called here, should call convert_bitmapFrame later for display
    inline int convert_hardwareFrame(AVFrame* pFrame) {
        if (pFrame->format != hw_pix_fmt) return 0;

        av_frame_unref(pSWFrame);
        const int ret = av_hwframe_transfer_data(pSWFrame, pFrame, 0);
        if (ret < 0) return ret;

        av_frame_unref(pFrame);
        av_frame_move_ref(pFrame, pSWFrame);
        return 0;
    }

    // Convert a bitmap frame to the requested output pixel format.
    inline int convert_bitmapFrame(AVFrame* pFrame, const FrameDataCallBack& callBack) {
        // DWORD row alignment also preserves the Windows BGR24 bitmap contract.
        const auto size = av_image_get_buffer_size(options.outputFormat, pFrame->width, pFrame->height, 4);
        if (size < 0) return size;
        try {
            convertedFrameBuffer.resize(size);
        } catch (const std::bad_alloc&) {
            return AVERROR(ENOMEM);
        }
        swsContext = sws_getCachedContext(swsContext, pFrame->width, pFrame->height,
            static_cast<AVPixelFormat>(pFrame->format), pFrame->width, pFrame->height,
            options.outputFormat, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!swsContext) {
            if (!sws_isSupportedInput(static_cast<AVPixelFormat>(pFrame->format)) ||
                !sws_isSupportedOutput(options.outputFormat)) return AVERROR(EINVAL);
            return AVERROR(ENOMEM);
        }
        uint8_t* output[4] = {};
        int strides[4] = {};
        const int ret = av_image_fill_arrays(output, strides, convertedFrameBuffer.data(),
            options.outputFormat, pFrame->width, pFrame->height, 4);
        if (ret < 0) return ret;
        const int rows = sws_scale(swsContext, pFrame->data, pFrame->linesize, 0, pFrame->height, output, strides);
        if (rows < 0) return rows;
        if (rows != pFrame->height) return AVERROR_INVALIDDATA;
        callBack(output[0], strides[0], rows);
        return 0;
    }

    inline int convert_frame(AVCodecContext* pCodecContext,
        AVFrame* pFrame, const FrameDataCallBack& callBack) {
        // data invalid, do not trigger callback, in case of get a black frame
        if (!pFrame->data[0]) {
#if defined(__ANDROID__) && defined(HW_DECODE)
            // Surface output stores the MediaCodec render buffer in data[3].
            if (!(bHWDecode && bCopyToTexture && pFrame->format == AV_PIX_FMT_MEDIACODEC && pFrame->data[3])) return 0;
#elif defined(__APPLE__) && defined(HW_DECODE)
            // VideoToolbox keeps its CVPixelBuffer in data[3] for hardware transfer.
            if (!(bHWDecode && pFrame->format == AV_PIX_FMT_VIDEOTOOLBOX && pFrame->data[3])) return 0;
#else
            return 0;
#endif
        }

        int ret = 0;
#ifdef HW_DECODE
        if (bHWDecode && bCopyToTexture) {
            pAdapter->convert_textureFrame(pCodecContext, pFrame, callBack);
            av_frame_unref(pFrame);
            return 0;
        }
        if (bHWDecode) ret = convert_hardwareFrame(pFrame);
#endif
        if (ret >= 0) ret = convert_bitmapFrame(pFrame, callBack);
        av_frame_unref(pFrame);
        return ret;
    }

	inline int decode_frame(const FrameDataCallBack& callBack) {
		SyncState syncState;

		do {
			// calc delay
			syncState = get_syncState();

			// decode
			switch (syncState) {
				// video is faster, wait
			case SyncState::SYNC_VIDEOFASTER:
				return 0;
				// decode new video frame
			case SyncState::SYNC_CLOCKFASTER:
			case SyncState::SYNC_SYNC:
				int response = fill_decode([&]() {
					return decode_videoFrame(pVLastFrame);
				});

                // The source can temporarily have no data. Retry on the next tick.
                if (response == AVERROR(EAGAIN)) return 0;

				if (response < 0) {
					//auto e1 = AVERROR_EOF;
					//auto e2 = AVERROR(EINVAL);
					//auto e3 = AVERROR(ENOMEM);

					return response;
				}

				break;
			}

		} while (syncState != SyncState::SYNC_SYNC);

        return convert_frame(pVCodecContext, pVLastFrame, callBack);
	}

	// Drain
	// https://ffmpeg.org/doxygen/5.0/group__lavc__encdec.html
	// End of stream situations. These require "flushing" (aka draining) the codec, as the codec might buffer multiple frames or packets internally for performance or out of necessity (consider B-frames). This is handled as follows:
	// - Instead of valid input, send NULL to the avcodec_send_packet() (decoding) or avcodec_send_frame() (encoding) functions. This will enter draining mode.
	// - Call avcodec_receive_frame() (decoding) or avcodec_receive_packet() (encoding) in a loop until AVERROR_EOF is returned. The functions will not return AVERROR(EAGAIN), unless you forgot to enter draining mode.
	// - Before decoding can be resumed again, the codec has to be reset with avcodec_flush_buffers().

	using Decoder = int(FFMpeg::*)(AVCodecContext*, AVFrame*, AVFrame*);

    // Send first. A rejected packet (including a null flush) must survive the receive.
    // After an accepted flush, receive only until the decoder reports EOF.
    int decode_packet(Input& input, AVCodecContext* codec, AVPacket* packet,
                      AVFrame* frame, AVFrame* output, Decoder decoder) {
        const bool eof = input == Input::flush || input == Input::drain;
        const auto* data = eof ? nullptr : packet;
        if (input != Input::drain) {
            const int ret = avcodec_send_packet(codec, data);
            if (ret == AVERROR(EAGAIN)) {
                input = eof ? Input::flush : Input::retry;
            } else if (ret < 0 && ret != AVERROR_EOF) {
                av_packet_unref(packet);
                input = Input::read;
                return ret;
            } else {
                input = eof ? Input::drain : Input::read;
            }
        }

        const int result = (this->*decoder)(codec, frame, output);
        if (input == Input::read) av_packet_unref(packet);
        return result;
    }

    inline int decode_frameCore(Input& input, PacketQueue& queue,
		AVCodecContext* pCodecContext, AVPacket* pPacket, AVFrame* pFrame, AVFrame* pLastFrame,
		Decoder decoder) {
        if (input == Input::read) {
            const int status = queue.get(pPacket);
            if (status == QUEUE_WAITING) return status;
            if (!status) input = Input::flush;
        }
        return decode_packet(input, pCodecContext, pPacket, pFrame, pLastFrame, decoder);
	}

	inline int decode_videoFrame(AVFrame* pLastFrame) {
        const int result = decode_frameCore(videoInput, videoQueue,
			pVCodecContext, pVPacket, pVFrame, pLastFrame,
			&FFMpeg::decode_vpacket);
		if (result != QUEUE_WAITING) bVideoFinish = result == AVERROR_EOF;
		return result;
	}

	inline int decode_audioFrame() {
        const int result = decode_frameCore(audioInput, audioQueue,
			pACodecContext, pAPacket, pAFrame, nullptr,
			&FFMpeg::decode_apacket);
		if (result != QUEUE_WAITING) bAudioFinish = result == AVERROR_EOF;
		return result;
	}

	// This function will handle the av_frame_unref
	// av_packet_unref is handled by caller
	inline int decode_vpacket(AVCodecContext* pVCodecContext, AVFrame* pFrame, AVFrame* pLastFrame) {
		// Return decoded output data (into a frame) from a decoder
		// https://ffmpeg.org/doxygen/trunk/group__lavc__decoding.html#ga11e6542c4e66d3028668788a1a74217c
		int response = avcodec_receive_frame(pVCodecContext, pFrame);

        if (response < 0) return response;

        const bool preview = frameSeek && frameSeek->preview;
        auto& pts = preview ? frameSeek->pts : videoPts;
        auto& clock = preview ? frameSeek->clock : videoClock;
        pts = sourceVideoPts(pFrame, clock);
        if (!preview && (pFrame->best_effort_timestamp != AV_NOPTS_VALUE || pFrame->pts != AV_NOPTS_VALUE)
            && audioState.anchorByteSeek()) {
            reset_sync(pts);
        }

#ifdef _CONSOLE
		if (bJumped) {
			printf("Cur video pts: %f\n", pts);
		}
#endif
        clock = pts + frameDuration(pFrame);

        av_frame_unref(pLastFrame);
        av_frame_move_ref(pLastFrame, pFrame);

		return response;
	}

	// This function will handle the av_frame_unref
	// av_packet_unref is handled by caller
	// return the decoded audio data length when success
	//https://github.com/brookicv/FFMPEG-study/blob/master/FFmpeg-playAudio.cpp
	inline int decode_apacket(AVCodecContext* pACodecContext, AVFrame* pFrame, AVFrame* pLastFrame) {
		struct FrameUnref {
			AVFrame* frame;
			~FrameUnref() { av_frame_unref(frame); }
		};
		const FrameUnref decoded{pFrame};
		int response = avcodec_receive_frame(pACodecContext, pFrame);
		if (response < 0 && response != AVERROR_EOF) return response;

		const bool decoderEnd = response == AVERROR_EOF;
        if (!decoderEnd) {
            const bool firstPts = audioState.observeInput(*pFrame, pAudioStream->time_base,
                timelineOriginSeconds, audioClock);
            if (firstPts && audioState.anchorByteSeek()) {
                // At unity PCM may already have been submitted before the first valid PTS.
                // Rebase the seek origin without replaying those samples as silence.
                const double submitted = audioOutputClock;
                const double callbackStart = audioCallbackStartPts;
                reset_sync(audioClock - submitted);
                audioClock += submitted;
                audioOutputClock = audioClock;
                audioCallbackStartPts += callbackStart;
            }
        }

		// frame to process
		auto pBaseFrame = pFrame;
		int totalAudioSize = 0;

		// Submit the decoded frame first, then collect all available filter output.
#ifdef AUDIO_TEMPO
		pBaseFrame = pAFilterFrame;
		if (!audioState.filterDraining()) {
			response = av_buffersrc_add_frame(buffersrc_ctx, decoderEnd ? nullptr : pFrame);
			if (response < 0) return response;
			if (decoderEnd) audioState.beginFilterDrain();
		}
#endif // AUDIO_TEMPO

		while (true) {
#ifdef AUDIO_TEMPO
			const FrameUnref filtered{pAFilterFrame};
			response = av_buffersink_get_frame(buffersink_ctx, pAFilterFrame);
			if (response == AVERROR(EAGAIN)) { break; }
			const bool end = response == AVERROR_EOF;
			if (response < 0 && !end) return response;
#else
			const bool end = decoderEnd;
#endif // AUDIO_TEMPO
			if (end && !swrContext) { break; }

			// update context to avoid crash
			if (!end && bUpdateSwr) {
                const int ret = init_swrContext(&pBaseFrame->ch_layout,
                    static_cast<AVSampleFormat>(pBaseFrame->format), pBaseFrame->sample_rate);
                if (ret < 0) return ret;
			}

			const int dst_nb_samples = end ? 4096 : swr_get_out_samples(swrContext, pBaseFrame->nb_samples);
			if (dst_nb_samples < 0) return dst_nb_samples;
			if (dst_nb_samples > (INT_MAX - totalAudioSize) / pcmFrameBytes) return AVERROR(ERANGE);
			const auto required = static_cast<size_t>(totalAudioSize + dst_nb_samples * pcmFrameBytes);
			if (required > audio_buf.size()) {
				try {
					audio_buf.resize(required);
				} catch (const std::bad_alloc&) {
					return AVERROR(ENOMEM);
				}
			}

			// Append each output block; flush remaining resampler samples at filter EOF.
			auto pOutput = audio_buf.data() + totalAudioSize;
			const int nb = swr_convert(swrContext, &pOutput, dst_nb_samples,
				end ? nullptr : pBaseFrame->extended_data, end ? 0 : pBaseFrame->nb_samples);
			if (nb < 0) return nb;
			if (nb == 0 && end) { break; }

			const double step = pcmFrameDuration();
			const double clockOffset = nb * step;
			const double blockPts = audioClock;
			if (totalAudioSize == 0) { audioPts = blockPts; }
			audioClock += clockOffset;
            audioState.accountOutput(clockOffset);

			const int discard = audioState.prerollSamples(blockPts, step, nb);
			const int bytes = (nb - discard) * pcmFrameBytes;
			if (discard) {
				std::memmove(pOutput, pOutput + discard * pcmFrameBytes, bytes);
				if (totalAudioSize == 0) { audioPts += discard * step; }
			}
			totalAudioSize += bytes;
#ifndef AUDIO_TEMPO
			if (!end) { break; }
#endif
		}

		if (totalAudioSize > 0) { return totalAudioSize; }
		return response == 0 ? AVERROR(EAGAIN) : response;
	}

	// ------------------------------------
	// Synchronize
	// ------------------------------------

    double frameDuration(const AVFrame* frame) const {
        if (frame->duration > 0) return frame->duration * av_q2d(pVideoStream->time_base);
        const auto rate = pVideoStream->avg_frame_rate;
        const double nominal = rate.num > 0 && rate.den > 0 ? av_q2d(av_inv_q(rate)) : 0.04;
        // Use repeated fields only when the frame has no explicit duration.
        return nominal * (1.0 + 0.5 * frame->repeat_pict);
    }

	inline double get_externalClock() const {
        if (externalTimer == 0) return externalPosition;
        return externalPosition + (bPause ? 0.0 : (get_curTime() - externalTimer) * atempo);
    }

    inline double get_audioClock() const {
        if (!pAudioStream) return audioClock;
        // Only interpolate through audio actually submitted in this callback.
        // Decoded-but-buffered PCM and an unfilled EOF/starvation tail are not played.
        const double submitted = (std::max)(0.0, audioOutputClock - audioCallbackStartPts);
        const double elapsed = bPause ? 0.0
            : (std::max)(0.0, get_curTime() - audioCallbackStartTimer);
        const double played = elapsed * audioCallbackTempo;
        // EOF compares against the exact endpoint. Avoid rounding it down by one ULP.
        if (played >= submitted) return audioOutputClock;
        return audioCallbackStartPts + played;
    }

    bool audioDrained() const {
        return bAudioFinish && audio_buf_index >= audio_buf_size;
    }

    // Called with audioLock held. Reading the master never changes the clock origin.
    double get_masterClock() const {
#ifdef _EXTERNAL_CLOCK_SYNC
        return get_externalClock();
#else
        if (bNoAudio) return get_externalClock();
        const double audio = get_audioClock();
        if (!audioState.clockEnded()) return audio;
        if (audio < audioOutputClock) return audio;
        return get_externalClock();
#endif
    }

    // The last submitted PCM keeps its original tempo across pause and speed changes.
    void anchorAudioEnd() {
        externalPosition = audioOutputClock;
        externalTimer = audioCallbackStartTimer
            + (audioOutputClock - audioCallbackStartPts) / audioCallbackTempo;
    }

    void rebaseExternalClock() {
        if (audioState.clockEnded() && get_audioClock() < audioOutputClock) {
            anchorAudioEnd();
            return;
        }
        externalPosition = get_externalClock();
        externalTimer = get_curTime();
    }

	inline SyncState get_syncState() {
		auto delay = videoPts - frameLastPts;

		if (delay <= 0 || delay >= 1) {
			delay = frameLastDelay;
		}

		frameLastPts = videoPts;
		frameLastDelay = delay;

        const auto syncClock = get_masterClock();

		const auto diff = videoPts - syncClock;

		const auto syncThreshold = delay > AV_SYNC_THRESHOLD
			                           ? delay
			                           : AV_SYNC_THRESHOLD;

		if (fabs(diff) < AV_NOSYNC_THRESHOLD) {
			// audio is faster
			if (diff <= -syncThreshold) {
				return SyncState::SYNC_CLOCKFASTER;
			}

			// video is faster
            if (diff >= syncThreshold) {
                return SyncState::SYNC_VIDEOFASTER;
            }

            return SyncState::SYNC_SYNC;
        }

		return SyncState::SYNC_SYNC;
	}

	inline void reset_sync(const double targetPts = 0) {
        externalPosition = targetPts;
        externalTimer = get_curTime();
        videoPts = targetPts;
		audioPts = targetPts;

		videoClock = targetPts;
		audioClock = targetPts;

		frameLastPts = targetPts;
		frameLastDelay = 40e-3;

        audioOutputClock = audioCallbackStartPts = targetPts;
        audioCallbackTempo = atempo;
        audioCallbackStartTimer = get_curTime();
	}

	inline void reset_finishState() {
		bReadFinish = false;
		bAudioFinish = false;
		bVideoFinish = false;
        av_packet_unref(pVPacket);
        av_packet_unref(pAPacket);
        videoInput = audioInput = Input::read;
		bFinish = false;
	}

	static inline double get_curTime() {
		return static_cast<double>(av_gettime_relative()) / 1000000.0;
	}

	// ------------------------------------
	// Loop
	// ------------------------------------

	inline int handleLoop() {
		int response = 0;

		if (bLoop && bFinish) {
			response = set_videoPosition();
		}

		return response;
	}

    int receiveVideoFrame(AVCodecContext* codec, AVFrame*, AVFrame* output) {
        return avcodec_receive_frame(codec, output);
    }

public:
    struct VideoTiming {
        double pts;      // Seconds relative to the stream origin; NaN if unavailable.
        double duration;
    };

    enum class VideoAction { wait, skip, display };

    void interruptVideoRead(bool interrupt) { interruptVideo = interrupt; }
    void pauseForVideoPreroll(bool pending) { audioPreroll = pending; }

    int readVideoSlot(AVFrame* frame, VideoTiming& timing, bool& decoderFailed) {
        int decoded = 0;
        const int result = fill_decode([&] {
            if (interruptVideo.load() || (options.cancelOpen && options.cancelOpen->load())) return AVERROR_EXIT;
            decoded = decode_frameCore(videoInput, videoQueue,
                pVCodecContext, pVPacket, pVFrame, frame, &FFMpeg::receiveVideoFrame);
            return decoded;
        });
        // A demux failure follows QUEUE_WAITING, even when it has the same error code.
        decoderFailed = decoded < 0 && decoded != AVERROR_EOF && decoded != AVERROR(EAGAIN);
        if (result >= 0) {
            // The slot owns the decoder output, including pts, pkt_dts and best_effort_timestamp.
            timing.pts = sourceVideoPts(frame, std::numeric_limits<double>::quiet_NaN());
            timing.duration = frameDuration(frame);
        }
        return result;
    }

    // The queue may sample the clock, but only the playback owner presents frames.
    // Never block a queue cancellation behind audio I/O.
    bool videoClockSnapshot(double& seconds, double& speed) {
        std::unique_lock lock(audioLock, std::try_to_lock);
        if (!lock) return false;
        const bool running = !bPause && !audioPreroll && !audioState.awaitingSeekPts();
        if (running) {
            speed = atempo;
            seconds = get_masterClock();
        }
        if (!running) speed = 0;
        return true;
    }

    template<class Schedule>
    VideoAction consumeVideoSlot(AVFrame* frame, const VideoTiming& timing, bool preview,
                                 double fallback, Schedule schedule) {
        std::unique_lock lock(audioLock, std::defer_lock);
        if (preview) lock.lock();
        else if (!lock.try_lock()) return VideoAction::wait;
        const double pts = std::isnan(timing.pts) ? (preview ? fallback : videoClock) : timing.pts;
        const bool anchor = audioState.awaitingSeekPts() && !std::isnan(timing.pts);
        const auto action = schedule(pts, anchor ? pts : get_masterClock());
        if (action == VideoAction::wait || (preview && action == VideoAction::skip)) return action;
        if (anchor && audioState.anchorByteSeek()) reset_sync(pts);
        videoPts = pts;
        videoClock = pts + timing.duration;
        if (preview) { audioPts = pts; audioClock = videoClock; }
        if (action == VideoAction::display) {
            av_frame_unref(pVLastFrame);
            av_frame_move_ref(pVLastFrame, frame);
        }
        return action;
    }

    int deliverVideoSlot(const FrameDataCallBack& callback) {
        return convert_frame(pVCodecContext, pVLastFrame, callback);
    }

    void finishVideoSlots() {
        std::lock_guard lock(audioLock);
        bVideoFinish = true;
        bFinish = bReadFinish.load();
    }

    bool holdingPreviewImage() const { return heldPreviewImage; }

private:
    bool isImageFormat() const {
        const std::string_view name = pFormatContext->iformat->name;
        return name == "image2" || name.find("_pipe") != std::string_view::npos;
    }

    double sourceVideoPts(const AVFrame* frame, double clock) const {
        const auto timestamp = frame->best_effort_timestamp != AV_NOPTS_VALUE
            ? frame->best_effort_timestamp : frame->pts;
        return timestamp == AV_NOPTS_VALUE ? clock
            : static_cast<double>(timestamp) * av_q2d(pVideoStream->time_base)
                - timelineOriginSeconds;
    }



private:
    // Only construction translates native errors into playback exceptions.
    void finishInitialization(int result) {
        if (result < 0) throw FFMpegException::InputFailure(result);

        result = init_streamInfo();
        if (result < 0) throw FFMpegException::InputFailure(result);

        result = init_general();
        if (result < 0) throw FFMpegException(FFMpegException_InitFailed, result);
        if (!bNoAudio) {
            result = set_audioTempo(ATEMPO_DEFAULT);
            if (result < 0) throw FFMpegException(FFMpegException_FilterInitFailed, result);
        }
    }
    FFMpeg() = default;
public:
    FFMpeg(const FFMpeg&) = delete;
    FFMpeg& operator=(const FFMpeg&) = delete;
    //Load from file
	explicit FFMpeg(const std::string& filePath, const FFMpegOptions& opt = FFMpegOptions()) : FFMpeg() {
        options = opt;
        finishInitialization(options.createInput
            ? init_formatContext(&pFormatContext, playbackIO)
            : init_formatContext(&pFormatContext, filePath.c_str()));
    }

    explicit FFMpeg(const std::wstring& filePath, const FFMpegOptions& opt = FFMpegOptions())
        : FFMpeg(to_byte_string(filePath, CP_UTF8), opt) {}

	//Load from memory
	//https://blog.csdn.net/leixiaohua1020/article/details/12980423
	FFMpeg(unsigned char* pBuffer, const size_t bfSz, const FFMpegOptions& opt = FFMpegOptions()) : FFMpeg() {
        if (!pBuffer || !bfSz) throw FFMpegException::InputFailure(AVERROR(EINVAL));

        options = opt;
        borrowedMemory = pBuffer;
        options.createInput = ofe::avio::fromMemory(pBuffer, bfSz);
        finishInitialization(init_formatContext(&pFormatContext, playbackIO));
    }

	~FFMpeg() {
        interruptVideo = true;

		bExit = true;

		// Wait for the active audio callback to finish.
        std::lock_guard lock(audioLock);

		// must be flushed before free the context
		audioQueue.flush();
		videoQueue.flush();

		av_packet_free(&pPacket);

		av_packet_free(&pVPacket);
		av_packet_free(&pAPacket);

		av_frame_free(&pVFrame);
		av_frame_free(&pAFrame);

		av_frame_free(&pVLastFrame);

#ifdef AUDIO_TEMPO
		av_frame_free(&pAFilterFrame);
#endif //  AUDIO_TEMPO

#ifdef HW_DECODE
		av_frame_free(&pSWFrame);
#endif // HW_DECODE		

#ifdef AUDIO_TEMPO
		avfilter_graph_free(&filter_graph);
#endif //  AUDIO_TEMPO

		sws_freeContext(swsContext);
		swr_free(&swrContext);
        av_channel_layout_uninit(&targetChannelLayout);

        // Delegated construction also runs this destructor when opening/probing
        // or codec initialization fails before the adaptor factory is reached.
        if (pAdapter) {
            pAdapter->FreeContext(VCodecCtxQpaque.hTextureCtx);
            pAdapter->FreeContext(VGetCodecCtxQpaque.hTextureCtx);
        }
        
        avcodec_free_context(&pVCodecContext);
		avcodec_free_context(&pVGetCodecContext);
		avcodec_free_context(&pACodecContext);

		avformat_close_input(&pFormatContext);
		avformat_close_input(&pSeekFormatContext);

#ifdef HW_DECODE
		av_buffer_unref(&hw_device_ctx);
#endif // HW_DECODE		

        previewIO.reset();
        playbackIO.reset();
	}

	// ------------------------------------
	// Pause
	// ------------------------------------

	inline bool get_pause() const {
		return this->bPause;
	}

	inline void set_pause(const bool bPause, const bool bUpdatePts = true) {
        std::lock_guard lockHelper(audioLock);
        if (this->bPause == bPause) return;
        if (bUpdatePts) {
            audioCallbackStartPts = get_audioClock();
            audioCallbackStartTimer = get_curTime();
            rebaseExternalClock();
        } else if (externalTimer == 0) {
            externalTimer = get_curTime();
        }
        this->bPause = bPause;
    }

	// ------------------------------------
	// Play control
	// ------------------------------------

	inline void set_loop(const bool bLoop) {
		this->bLoop = bLoop;
	}

	inline bool get_loopState() const {
		return bLoop;
	}

	inline bool get_finishState() const {
		return bFinish;
	}

	// ------------------------------------
	// Video info
	// ------------------------------------

	inline const uint8_t* get_memBufSrc() const {
        return borrowedMemory;
    }

	inline int64_t get_videoPosition() const {
		std::lock_guard lock(audioLock);
		return static_cast<int64_t>(videoPts * 1000);
	}

	inline int64_t get_videoDuration() const {
		return totalTimeInMs;
	}

    inline int64_t get_videoFrameCount() const {
        return frameCount;
    }

    bool isSingleFrame() const {
        if (heldPreviewImage) return true;
        if (pVideoStream->nb_frames != 0) return pVideoStream->nb_frames == 1;
        // A short video's estimated frame count may truncate to one.
        return frameCount == 1 && isImageFormat();
    }

	inline int get_width() const {
		return pVideoStream->codecpar->width;
	}

	inline int get_height() const {
		return pVideoStream->codecpar->height;
	}

	// ------------------------------------
	// Hardware decode
	// ------------------------------------

    inline bool get_copyToTextureState() const {
        return get_hwDecodeState() && bCopyToTexture;
    }

	inline bool get_hwDecodeState() const {
		return bHWDecode;
	}

	inline const wchar_t* get_hwDeviceName() const {
		return get_hwDeviceNameByType(bHWDecode ? hw_type : AV_HWDEVICE_TYPE_NONE);
	}

    inline AVHWDeviceType get_hwDeviceType() const {
        return bHWDecode ? hw_type : AV_HWDEVICE_TYPE_NONE;
    }

	inline static const wchar_t* get_hwDeviceNameByType(const AVHWDeviceType type) {
		switch (type)
		{
		case AV_HWDEVICE_TYPE_NONE:
			return L"NONE";
		case AV_HWDEVICE_TYPE_VDPAU:
			return L"VDPAU";
		case AV_HWDEVICE_TYPE_CUDA:
			return L"CUDA";
		case AV_HWDEVICE_TYPE_VAAPI:
			return L"VAAPI";
		case AV_HWDEVICE_TYPE_DXVA2:
			return L"DXVA2";
		case AV_HWDEVICE_TYPE_QSV:
			return L"QSV";
		case AV_HWDEVICE_TYPE_VIDEOTOOLBOX:
			return L"VIDEOTOOLBOX";
		case AV_HWDEVICE_TYPE_D3D11VA:
			return L"D3D11VA";
		case AV_HWDEVICE_TYPE_DRM:
			return L"DRM";
		case AV_HWDEVICE_TYPE_OPENCL:
			return L"OPENCL";
		case AV_HWDEVICE_TYPE_MEDIACODEC:
			return L"MEDIACODEC";
		case AV_HWDEVICE_TYPE_VULKAN:
			return L"VULKAN";
		case AV_HWDEVICE_TYPE_D3D12VA:
			return L"D3D12VA";
		}

		return L"NONE";
	}

	inline static AVHWDeviceType get_hwDeviceTypeByName(const std::wstring& deviceName) {
		if (StrIEqu(deviceName.c_str(), L"NONE")) {
			return AV_HWDEVICE_TYPE_NONE;
		}
		if (StrIEqu(deviceName.c_str(), L"VDPAU")) {
			return AV_HWDEVICE_TYPE_VDPAU;
		}
		if (StrIEqu(deviceName.c_str(), L"CUDA")) {
			return AV_HWDEVICE_TYPE_CUDA;
		}
		if (StrIEqu(deviceName.c_str(), L"VAAPI")) {
			return AV_HWDEVICE_TYPE_VAAPI;
		}
		if (StrIEqu(deviceName.c_str(), L"DXVA2")) {
			return AV_HWDEVICE_TYPE_DXVA2;
		}
		if (StrIEqu(deviceName.c_str(), L"QSV")) {
			return AV_HWDEVICE_TYPE_QSV;
		}
		if (StrIEqu(deviceName.c_str(), L"VIDEOTOOLBOX")) {
			return AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
		}
		if (StrIEqu(deviceName.c_str(), L"D3D11VA")) {
			return AV_HWDEVICE_TYPE_D3D11VA;
		}
		if (StrIEqu(deviceName.c_str(), L"DRM")) {
			return AV_HWDEVICE_TYPE_DRM;
		}
		if (StrIEqu(deviceName.c_str(), L"OPENCL")) {
			return AV_HWDEVICE_TYPE_OPENCL;
		}
		if (StrIEqu(deviceName.c_str(), L"MEDIACODEC")) {
			return AV_HWDEVICE_TYPE_MEDIACODEC;
		}
		if (StrIEqu(deviceName.c_str(), L"VULKAN")) {
			return AV_HWDEVICE_TYPE_VULKAN;
		}

		return AV_HWDEVICE_TYPE_NONE;
	}

	// ------------------------------------
	// Video control
	// ------------------------------------

	inline int get_streamIndex() const {
		int stream_index = -1;

		if (video_stream_index >= 0) { stream_index = video_stream_index; }
		else if (audio_stream_index >= 0) { stream_index = audio_stream_index; }

		return stream_index;
	}

	// seek to given time stamp
	// call goto_videoPosition to next valid frame if needed
	inline int set_videoPosition(int64_t ms = 0, const int flags = SeekFlags) {
        std::lock_guard lockHelper(audioLock);
        return setVideoPositionLocked(ms, flags);
    }

private:
    int setVideoPositionLocked(int64_t ms, int flags) {
        const int stream_index = get_streamIndex();
        if (stream_index == -1) { return -1; }

        const auto seekFlags = SeekFlagBits(flags);
        const bool byteSeek = (seekFlags & AVSEEK_FLAG_BYTE) != 0;
#ifdef AUDIO_TEMPO
        PendingAudioFilters next;
        if (!bNoAudio) {
            const int result = prepareAudioFilters(next, atempo);
            if (result < 0) return result;
        }
#endif
        if (!byteSeek) ms = Range(ms, static_cast<int64_t>(0), get_videoDuration());

		int response = seekFrame(pFormatContext, stream_index, ms, flags);

		if (response < 0) { return response; }
        ++seekGeneration;

		if (video_stream_index >= 0) {
			videoQueue.flush();
            gpu_flushCodecAndWait(pVCodecContext);
		}

		if (audio_stream_index >= 0) {
			audioQueue.flush();
			avcodec_flush_buffers(pACodecContext);
		}

        audio_buf_size = audio_buf_index = 0;
        // Flushing the decoder does not reset its cumulative frame count.
        frameNumAtSeek = pVCodecContext->frame_num;
        previewFromStart = !byteSeek && ms == 0;
#ifdef AUDIO_TEMPO
        if (!bNoAudio) installAudioFilters(next);
#endif
        if (byteSeek) {
            audioState.resetForByteSeek();
            reset_sync();
        } else {
            const double seconds = ms / 1000.0;
            audioState.resetForTimeSeek(seconds);
            reset_sync(seconds);
        }
        reset_finishState();

#ifdef _CONSOLE
		bJumped = true;
		const auto oldPos = static_cast<int64_t>(videoPts * 1000);

		printf("Cur Video Pts: %f, Cur Clock: %f, Cur Pos: %lld, Jump to MS: %zu\n", videoPts, videoClock, oldPos, ms);
#endif

		return response;
	}

    int decodeAtPosition(int64_t ms, int flags, bool reposition, const FrameDataCallBack& callBack) {
        uint64_t beforeCallback;
        const unsigned char* presented = nullptr;
        int stride = 0, height = 0, response = 0;
        bool updated = false;
        {
            std::lock_guard lockHelper(audioLock);
            if (reposition) {
                // Keep audio from reading past the target before forwardFrame takes over.
                response = setVideoPositionLocked(ms, flags);
                if (response < 0) return response;
            } else {
                // A standalone goto can follow an earlier seek with intervening audio reads.
                if (video_stream_index >= 0) videoQueue.flush();
                if (audio_stream_index >= 0) {
                    audioQueue.flush();
                    avcodec_flush_buffers(pACodecContext);
                }
            }
            beforeCallback = seekGeneration;
            response = forwardFrame(pFormatContext, pVCodecContext, ms / 1000.0,
                [&](const unsigned char* data, int pitch, int rows) {
                    presented = data; stride = pitch; height = rows; updated = true;
                });
            audioPts = videoPts;
            audioClock = videoClock;
        }
        if (updated) callBack(presented, stride, height);
        if (response < 0) return response;
        // Rewind a zero preview unless the callback already repositioned playback.
        if (reposition && ms == 0 && !(SeekFlagBits(flags) & SeekFlag_NoRevert) && beforeCallback == seekGeneration)
            return set_videoPosition(0, flags);
        return response;
    }

public:
    inline int goto_videoPosition(const size_t ms, const FrameDataCallBack& callBack) {
        return decodeAtPosition(ms, SeekFlags, false, callBack);
    }

	// get video frame of given time stamp
	inline int get_videoFrame(const size_t ms, const bool bAccurateSeek, const FrameDataCallBack& callBack) {
		// update context
		if (!pSeekFormatContext) {
            const auto result = options.createInput
                ? init_formatContext(&pSeekFormatContext, previewIO, pFormatContext->iformat)
                : init_formatContext(&pSeekFormatContext, pFormatContext->url, pFormatContext->iformat);
            if (result < 0) return result;
        }

        if (!pVGetCodecContext) {
            VGetCodecCtxQpaque.hw_pix_fmt = VCodecCtxQpaque.hw_pix_fmt;
            if (const int ret = init_videoCodecContext(&pVGetCodecContext, &VGetCodecCtxQpaque); ret < 0) {
                avcodec_free_context(&pVGetCodecContext);
                return ret;
            }
		}

        if (!VGetCodecCtxQpaque.hTextureCtx) {
            VGetCodecCtxQpaque.hTextureCtx = pAdapter->AllocContext();
        }

        // copy opaque context
        pAdapter->CopyContext(VCodecCtxQpaque.hTextureCtx, VGetCodecCtxQpaque.hTextureCtx);

		int response = seekFrame(pSeekFormatContext, video_stream_index, ms);

        if (response < 0) return response;

        gpu_flushCodecAndWait(pVGetCodecContext);
		response = forwardFrame(pSeekFormatContext, pVGetCodecContext, ms / 1000.0, callBack, bAccurateSeek);

		return response;
	}

    // Shared policy previously implemented in the Windows Fusion wrapper.
    int seek(int64_t ms, int flags, bool accurate, const FrameDataCallBack& callback) {
        if (heldPreviewImage) return 0;
        ms = std::max<int64_t>(ms, 0);
        const bool single = isSingleFrame();
        const auto bits = SeekFlagBits(flags);
        const bool bGoto = single || (accurate && !(bits & AVSEEK_FLAG_BYTE));
        if (!bGoto || (bits & SeekFlag_NoGoto))
            return single ? 0 : set_videoPosition(ms, flags);

        // Still images need a decode without repositioning their demuxer.
        return decodeAtPosition(ms, flags, !single, callback);
    }

	// read next frame and handle loop automatically
    inline int get_nextFrame(const FrameDataCallBack& callBack) {
        int response = handleLoop();
        const unsigned char* presented = nullptr;
        int stride = 0, height = 0;
        bool updated = false;
        {
            std::lock_guard lockHelper(audioLock);
            if (!bFinish) response = decode_frame([&](const unsigned char* data, int pitch, int rows) {
                presented = data; stride = pitch; height = rows; updated = true;
            });
            // Preserve Windows' existing video-only fluent-loop policy.
            bFinish = bReadFinish && bVideoFinish;
#ifdef _CONSOLE
            bJumped = false;
#endif
        }
        if (updated) callBack(presented, stride, height);
        return response;
    }
public:
    bool holdCompletedImage() {
        if (!bFinish || !previewFromStart || pVCodecContext->frame_num - frameNumAtSeek != 1) return false;
        if (!isImageFormat()) return false;
        heldPreviewImage = true;
        frameCount = 1;
        bFinish = false;
        return true;
    }


public:
    bool has_audio() const { return !bNoAudio; }
    bool audio_finished() {
        std::lock_guard lockHelper(audioLock);
        return bNoAudio || audioDrained();
    }
    bool playback_finished() {
        std::lock_guard lockHelper(audioLock);
        if (!bFinish) return false;
        if (bNoAudio)
            return totalTimeInMs == INT64_MAX || get_externalClock() * 1000.0 >= totalTimeInMs;
        if (!audioDrained()) return false;
        if (get_audioClock() < audioOutputClock) return false;
        // When audio ends first, the external clock runs through the last picture.
        return get_masterClock() >= videoClock;
    }
    double get_playbackClock() {
        std::lock_guard lockHelper(audioLock);
        return get_masterClock() * 1000.0;
    }

	// ------------------------------------
	// Volume
	// ------------------------------------

	// range: 0 ~ 100
	inline void set_volume(const int volume) {
        std::lock_guard lockHelper(audioLock);
		this->volume = static_cast<int>((Range(volume, 0, 100) / 100.0) * maxVolume);
	}

	// range: 0 ~ 100
	inline int get_volume() const {
		return static_cast<int>((static_cast<double>(volume) / maxVolume) * 100);
	}

	// range: 0 ~ 128
	inline void set_sdl_volume(const int volume) {
        std::lock_guard lockHelper(audioLock);
		this->volume = Range(volume, 0, maxVolume);
	}

	// range: 0 ~ 128
	inline int get_sdl_volume() const {
		return volume;
	}

	// ------------------------------------
	// Audio control
	// ------------------------------------

    inline int set_audioTempo(float value) {
        std::lock_guard lockHelper(audioLock);
#ifdef AUDIO_TEMPO
        const auto newTempo = value > 0 ? (std::min)(value, ATEMPO_MAX) : ATEMPO_DEFAULT;
        if (NearlyEqualFLT(atempo, newTempo) && (bNoAudio || filter_graph)) return 0;
        if (!bNoAudio) {
            PendingAudioFilters next;
            const int result = prepareAudioFilters(next, newTempo);
            if (result < 0) return result;
            installAudioFilters(next);
        }
        rebaseExternalClock();
        atempo = newTempo;
#else
        atempo = ATEMPO_DEFAULT;
#endif
        return 0;
    }

	inline float get_audioTempo() const {
		return this->atempo;
	}

	using Setter = std::function<void* (void* dst, int val, size_t size)>;
	using Mixer = std::function<void(void* dst, const void* src, size_t len, int volume)>;

	inline int audio_fillData(uint8_t* stream, int len, const Setter& setter, const Mixer& mixer) {
        std::lock_guard lockHelper(audioLock);

        const int requested = len;
		setter(stream, 0, len);

		bool bValid = !bNoAudio && !bExit && !bPause && !audioPreroll;
		if (!bValid) { return 0; }
        if (audioDrained()) return 0;
        const double callbackStart = get_curTime();
        const double secondsPerFrame = pcmFrameDuration();
        const double secondsPerByte = secondsPerFrame / pcmFrameBytes;

		// check the lenth remain in audio cache
		while (len > 0) {
			if (bExit) { break; }

			// check if we need to decode
			if (audio_buf_index >= audio_buf_size) {
				// We have already sent all our data; get more
				// decode new frame, and return the data length. audio_buf may contain more than one frame data				
				int response = fill_decode([&] () {
					return decode_audioFrame();
				});

				// If error, output silence.
                if (response < 0) {
                    audio_buf_size = audio_buf_index = 0;
#ifndef _EXTERNAL_CLOCK_SYNC
                    if (audioDrained()) {
                        audioState.finishClock();
                        anchorAudioEnd();
                    }
#endif
                    return requested - len;
                }
				else {
					// return the audio data length
                    audio_buf_size = response;
                }

				// reset write index
				audio_buf_index = 0;
			}

            // An empty EOF callback must not replace the last real submission.
            if (len == requested) {
                audioCallbackStartPts = audioOutputClock;
                audioCallbackTempo = atempo;
                audioCallbackStartTimer = callbackStart;
            }

            // Preserve a source's delayed audio start as silence on the output
            // timeline instead of jumping the video master clock to the first sample.
            const double bufferedPts = audioPts + audio_buf_index * secondsPerByte;
            if (bufferedPts > audioOutputClock + secondsPerFrame) {
                const int silence = static_cast<int>((std::min)(static_cast<double>(len / pcmFrameBytes),
                    std::ceil((bufferedPts - audioOutputClock) / secondsPerFrame))) * pcmFrameBytes;
                if (silence) {
                    len -= silence; stream += silence; audioOutputClock += silence * secondsPerByte;
                    continue;
                }
            }
			// calculate the remain length of decode cache, protect if exceeds
			int wt_stream_len = static_cast<int>(audio_buf_size - audio_buf_index);
			if (wt_stream_len > len) { wt_stream_len = len; }

			// mix audio steam from given index
			mixer(stream, audio_buf.data() + audio_buf_index, wt_stream_len, volume);

			// update
			len -= wt_stream_len;
			stream += wt_stream_len;
            audio_buf_index += wt_stream_len;
            audioOutputClock += wt_stream_len * secondsPerByte;
		}

        return requested - len;
    }
};
