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

#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <format>
#include <thread>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <mutex>
#include <functional>
#include <inttypes.h>

#include "MemView.h"
#include "LockHelper.h"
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

// SDL
#include <SDL.h>
#include <SDL_thread.h>

// SDL audio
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
constexpr auto AVIO_BUFFER_SIZE = 4 * 1024;

// Probe
constexpr auto PROBE_SIZE = 32 * 4096;

// Sync
constexpr auto AV_SYNC_THRESHOLD = 0.01;
constexpr auto AV_NOSYNC_THRESHOLD = 10.0;

// Queue size
constexpr auto MAX_AUDIOQ_SIZE = 5 * 16 * 1024;
constexpr auto MAX_VIDEOQ_SIZE = 5 * 256 * 1024;

// Queue state
constexpr auto END_OF_QUEUE = AVERROR_EOF;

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

	explicit FFMpegException(const int flag) :std::runtime_error(GetInfo(flag)), _flag(flag) {}
};

#ifdef _DEBUG
constexpr auto FFMpegError_EOF = AVERROR_EOF;
constexpr auto FFMpegError_EAGAIN = AVERROR(EAGAIN);
constexpr auto FFMpegError_EINVAL = AVERROR(EINVAL);
constexpr auto FFMpegError_ENOMEM = AVERROR(ENOMEM);
#endif

// Defines				   
constexpr auto SeekFlag_NoGoto = 0x0001 << 16;
constexpr auto SeekFlag_NoRevert = 0x0002 << 16;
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
    std::function<decltype(FFMpegAdapterFactory)> adapterFactory = FFMpegAdapterFactory;

	FFMpegOptions() = default;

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
	bool bExit = false;

	bool bLoop = false;
	bool bPause = true;	// used in audio

	double pausePts = 0;
	double unPausePts = 0;

	std::atomic_bool bReadFinish{false};
	bool bVideoFinish = false;
	bool bAudioFinish = false;

	bool bVideoSendEAgain = false;
	bool bAudioSendEAgain = false;

	bool bFinish = false;

#ifdef _CONSOLE
	bool bJumped = false;
#endif

	int volume = SDL_MIX_MAXVOLUME;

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

	bool bSeeking = false;
	double seekingTargetPts = 0.0;

    // update audio clock when seeking, or the video clock is used
//#define UPDATE_AUDIOCLOCK_WHEN_SEEKING
#ifdef UPDATE_AUDIOCLOCK_WHEN_SEEKING
    // actually decode audio and update clock, or estimate by packet pts
#define DECODE_AUDIO_WHEN_SEEKING
#endif

#ifdef UPDATE_AUDIOCLOCK_WHEN_SEEKING
    double seekingAudioClock = 0.0;
    double prevAudioClockOffset = 0.0;
#endif

#pragma endregion

#pragma region FFMpeg
	FFMpegOptions options;

	bool bFromMem = false;
	bool bNoAudio = false;
	bool bForceNoAudio = false;

	AVIOContext* pAvioContext = nullptr;
	AVIOContext* pSeekAvioContext = nullptr;

	MemView* pMemView = nullptr;
	MemView* pSeekMemView = nullptr;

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
    bool audioFilterDraining = false;
    bool audioClockStarted = false;
    bool audioTimestampAnchored = false;
    double audioUnanchoredDelay = 0;
    double audioDiscardBefore = 0;
    bool audioDiscardEnabled = true;
    bool seekClockPending = false;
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

    // Only the playback owner submits/consumes slots. The decoder runs their jobs in FIFO order.
    // A future publishes the frame and propagates a decoder exception to the owner.
    struct VideoDecodeQueue {
        struct Slot {
            AVFrame* frame = av_frame_alloc();
            std::shared_future<int> result;
            ~Slot() { av_frame_free(&frame); }
        };
        std::array<Slot, 2> slots;
        size_t head = 0, count = 0;
        std::mutex mutex;
        std::condition_variable changed;
        std::deque<std::packaged_task<int()>> jobs;
        bool stopping = false;
        std::thread worker;

        VideoDecodeQueue() {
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
    std::atomic_bool interruptVideo{false};
    std::atomic_bool openingFrame{false};
    bool accurateOpening = true;
    bool openingPreview = true;
    double openingTarget = 0;
    bool rewindAfterOpeningFrame = false;
    double openingPts = 0;
    double openingNextClock = 0;

    int64_t frameCount = 0;
    bool previewFromStart = true;
    bool heldPreviewImage = false;

	// buffer for format conversion
	uint8_t* pConvertedFrameBuffer = nullptr;
	// conversion buffer size
	int num_bytes = 0;

#pragma endregion

#pragma region Audio
	// buffer that holds PCM audio data
	uint8_t* audio_buf = nullptr;
	// decoded audio data length
	unsigned int audio_buf_size = 0;
    int audio_buf_capacity = AUDIO_BUFFER_SIZE;
	// total audio data write into stream
	unsigned int audio_buf_index = 0;

	double audioCallbackStartPts = 0;
    double audioOutputClock = 0;
    float audioCallbackTempo = ATEMPO_DEFAULT;
	double audioCallbackStartTimer = 0;

	// output
	void* audio_stream = nullptr;
	size_t audio_stream_len = 0;

	SDL_SpinLock audioLock = 0;
	bool bAudioCallbackPause = false;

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
        // do nothing: it's better to get paired
        sharedHardwareDevice = {};
    }

    inline static void hw_releaseSharedHardwareDevice() {
        // release all context
        for (auto& [deviceType, pDeviceContext] : sharedHardwareDevice) {
            av_buffer_unref(&pDeviceContext);
            auto p = pDeviceContext;
        }

        sharedHardwareDevice.clear();
    }

private:
    // update hardware device context to hw_device_ctx
    inline int hw_updateDeviceContext(const AVHWDeviceType type) {
        if (!bSharedHardWareDevice) {
            return av_hwdevice_ctx_create(&hw_device_ctx, type,
                nullptr, nullptr, 0);
        }

        if (sharedHardwareDevice.contains(type)) {
            hw_device_ctx = av_buffer_ref(sharedHardwareDevice[type]);

            return 0;
        }
        else {
            int err = 0;
            if ((err = av_hwdevice_ctx_create(&hw_device_ctx, type,
                nullptr, nullptr, 0)) < 0) {
                return err;
            }

            sharedHardwareDevice[type] = av_buffer_ref(hw_device_ctx);

            return 0;
        }
    }
    
    inline int hw_initDecoderDeviceContext(AVCodecContext* pCodecContext, const AVHWDeviceType type) {
        if (pAdapter && pAdapter->OwnsDecoderContext()) {
            return pAdapter->InitDecoder(pCodecContext);
        }
        int err = 0;
        if ((err = hw_updateDeviceContext(type)) < 0) {
            return err;
        }

		pCodecContext->hw_device_ctx = av_buffer_ref(hw_device_ctx);

		return 0;
	}
#endif

	inline void init_swrContext(const AVChannelLayout* in_ch_layout, const AVSampleFormat in_sample_fmt, const int in_sample_rate) {
		const auto ret = swr_alloc_set_opts2(&swrContext,
			&targetChannelLayout, TARGET_SAMPLE_FORMAT, TARGET_SAMPLE_RATE,
			in_ch_layout, in_sample_fmt, in_sample_rate,
			0, nullptr);

		if (ret != 0 || !swrContext || swr_init(swrContext) < 0) {
			throw FFMpegException(FFMpegException_InitFailed);
		}

		bUpdateSwr = false;
	}

#ifdef AUDIO_TEMPO
	// https://ffmpeg.org/doxygen/7.0/decode_filter_audio_8c-example.html
	inline int init_audioFilters(const AVFormatContext* fmt_ctx, AVCodecContext* dec_ctx,
		AVFilterGraph*& filter_graph, const char* filters_descr) {		
		if (this->bNoAudio) {
			return -1;
		}

		this->bAudioCallbackPause = true;
		this->audioQueue.pause();

        int ret = 0;
				
		// release
		avfilter_graph_free(&filter_graph);

		// re-alloc
		AVFilterInOut* inputs = avfilter_inout_alloc();
		AVFilterInOut* outputs = avfilter_inout_alloc();

		try {
			filter_graph = avfilter_graph_alloc();
			if (!outputs || !inputs || !filter_graph) {
				throw FFMpegException(FFMpegException_FilterInitFailed);
			}

			/* buffer audio source: the decoded frames from the decoder will be inserted here. */
			if(dec_ctx->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
				av_channel_layout_default(&dec_ctx->ch_layout, dec_ctx->ch_layout.nb_channels);
			}

			std::string chLayout;
			chLayout.resize(128, '\0');

			av_channel_layout_describe(&dec_ctx->ch_layout, chLayout.data(), chLayout.size());

			// match source
			AVRational time_base = fmt_ctx->streams[audio_stream_index]->time_base;

			const auto filterArgs = std::format("time_base={}/{}:sample_rate={}:sample_fmt={}:channel_layout={}"
				, time_base.num, time_base.den, dec_ctx->sample_rate,
				av_get_sample_fmt_name(dec_ctx->sample_fmt), chLayout);

			// create
			const AVFilter* abuffersrc = avfilter_get_by_name("abuffer");

			ret = avfilter_graph_create_filter(&buffersrc_ctx, abuffersrc, "in",
				filterArgs.c_str(), nullptr, filter_graph);
			if (ret < 0) {
				//av_log(NULL, AV_LOG_ERROR, "Cannot create audio buffer source\n");
				throw FFMpegException(FFMpegException_FilterInitFailed);
			}

			/* buffer audio sink: to terminate the filter chain. */
			const AVFilter* abuffersink = avfilter_get_by_name("abuffersink");

			ret = avfilter_graph_create_filter(&buffersink_ctx, abuffersink, "out",
				nullptr, nullptr, filter_graph);
			if (ret < 0) {
				//av_log(NULL, AV_LOG_ERROR, "Cannot create audio buffer sink\n");
				throw FFMpegException(FFMpegException_FilterInitFailed);
			}

			//ret = av_opt_set_int_list(buffersink_ctx, "sample_fmts", out_sample_fmts, -1,
			//	AV_OPT_SEARCH_CHILDREN);
			//if (ret < 0) {
			//	//av_log(NULL, AV_LOG_ERROR, "Cannot set output sample format\n");
			//	throw FFMpegException_FilterInitFailed;
			//}

			//ret = av_opt_set(buffersink_ctx, "ch_layouts", "mono",
			//	AV_OPT_SEARCH_CHILDREN);
			//if (ret < 0) {
			//	//av_log(NULL, AV_LOG_ERROR, "Cannot set output channel layout\n");
			//	throw FFMpegException_FilterInitFailed;
			//}

			//ret = av_opt_set_int_list(buffersink_ctx, "sample_rates", out_sample_rates, -1,
			//	AV_OPT_SEARCH_CHILDREN);
			//if (ret < 0) {
			//	//av_log(NULL, AV_LOG_ERROR, "Cannot set output sample rate\n");
			//	throw FFMpegException_FilterInitFailed;
			//}

			/*
			 * Set the endpoints for the filter graph. The filter_graph will
			 * be linked to the graph described by filters_descr.
			 */

			 /*
			  * The buffer source output must be connected to the input pad of
			  * the first filter described by filters_descr; since the first
			  * filter input label is not specified, it is set to "in" by
			  * default.
			  */
			outputs->name = av_strdup("in");
			outputs->filter_ctx = buffersrc_ctx;
			outputs->pad_idx = 0;
			outputs->next = nullptr;

			/*
			 * The buffer sink input must be connected to the output pad of
			 * the last filter described by filters_descr; since the last
			 * filter output label is not specified, it is set to "out" by
			 * default.
			 */
			inputs->name = av_strdup("out");
			inputs->filter_ctx = buffersink_ctx;
			inputs->pad_idx = 0;
			inputs->next = nullptr;

			if ((ret = avfilter_graph_parse_ptr(filter_graph, filters_descr,
				&inputs, &outputs, nullptr)) < 0) {
				throw FFMpegException(FFMpegException_FilterInitFailed);
			}
			
			if ((ret = avfilter_graph_config(filter_graph, nullptr)) < 0) {
				throw FFMpegException(FFMpegException_FilterInitFailed);
			}

			memset(audio_buf, 0, AUDIO_BUFFER_SIZE);
            bUpdateSwr = true;
            audioFilterDraining = false;
            audio_buf_size = audio_buf_index = 0;
            swr_free(&swrContext);

			/* Print summary of the sink buffer
			 * Note: args buffer is reused to store channel layout string */

			//const AVFilterLink* outlink = buffersink_ctx->inputs[0];
			//av_get_channel_layout_string(args, sizeof(args), -1, outlink->channel_layout);
			//av_log(NULL, AV_LOG_INFO, "Output: srate:%dHz fmt:%s chlayout:%s\n",
			//	(int)outlink->sample_rate,
			//	(char*)av_x_if_null(av_get_sample_fmt_name((AVSampleFormat)outlink->format), "?"),
			//	args);
		}
		// init failed
		catch (FFMpegException& e) {
			ret = e._flag;
		}

		avfilter_inout_free(&inputs);
		avfilter_inout_free(&outputs);

        this->audioQueue.restore();
		this->bAudioCallbackPause = false;

		return ret;
	}
#endif //  AUDIO_TEMPO

	// from file
	inline bool init_formatContext(AVFormatContext** ppFormatContext, const char* pFilePath,
		const AVInputFormat* fmt = nullptr) {
		*ppFormatContext = avformat_alloc_context();
		if (!*ppFormatContext) { return false; }
		

        (*ppFormatContext)->interrupt_callback = { [](void* opaque) -> int {
            return static_cast<FFMpeg*>(opaque)->interruptVideo.load();
        }, this };

		// convert to UTF-8 to avoid crash in some versions
		if (avformat_open_input(ppFormatContext, pFilePath, fmt, nullptr) != 0) {
			return false;
		}

		return true;
	}

    // From memory: borrow source data and manage the AVIO working buffer separately.
    static inline bool init_formatContext(AVFormatContext** ppFormatContext, AVIOContext** ppAvioContext,
        MemView** ppView, const unsigned char* source, const size_t size,
        const AVInputFormat* fmt = nullptr) {
        if (!source || size == 0 || size > INT_MAX) return false;

        *ppView = new MemView(source, static_cast<int>(size));
        auto buffer = static_cast<uint8_t*>(av_malloc(AVIO_BUFFER_SIZE));
        if (!buffer) return false;
        *ppAvioContext = avio_alloc_context(buffer, AVIO_BUFFER_SIZE, 0, *ppView,
            [](void* opaque, uint8_t* destination, int count) {
                return static_cast<MemView*>(opaque)->read(destination, count);
            }, nullptr,
            [](void* opaque, int64_t offset, int whence) {
                return static_cast<MemView*>(opaque)->seek(offset, whence);
            });
        if (!*ppAvioContext) {
            av_free(buffer);
            return false;
        }

        *ppFormatContext = avformat_alloc_context();
        if (!*ppFormatContext) return false;
        (*ppFormatContext)->pb = *ppAvioContext;
        (*ppFormatContext)->flags |= AVFMT_FLAG_CUSTOM_IO;
        // With no format hint, avformat performs probing through custom IO using
        // its own zero-padded probe storage. Cleanup frees the current AVIO buffer.
        return avformat_open_input(ppFormatContext, nullptr, fmt, nullptr) >= 0;
    }

	// init the given AVCodecContext by pVCodec, which must be valid before calling this
    inline int init_videoCodecContext(AVCodecContext** ppVCodecContext, AVCodecCtxOpaque* pOpaque = nullptr) {
		*ppVCodecContext = avcodec_alloc_context3(pVCodec);
		if (!*ppVCodecContext) {
			return FFMpegException_InitFailed;
		}

		if (avcodec_parameters_to_context(*ppVCodecContext, pVCodecParameters) < 0) {
			return FFMpegException_InitFailed;
		}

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

			if (hw_initDecoderDeviceContext((*ppVCodecContext), hw_type) < 0) {
				//throw FFMpegException_HWInitFailed;
                return FFMpegException_HWInitFailed;
			}
		}
#endif

		if (avcodec_open2(*ppVCodecContext, pVCodec, nullptr) < 0) {
			return FFMpegException_InitFailed;
		}


		return 0;
	}

	// init FFMpeg
	inline int init_general() {
#pragma region FFMpegInit
		// find stream
		pFormatContext->probesize = PROBE_SIZE;

		if (avformat_find_stream_info(pFormatContext, nullptr) < 0) {
			return FFMpegException_InitFailed;
		}
        timelineOriginSeconds = pFormatContext->start_time == AV_NOPTS_VALUE ? 0.0
            : pFormatContext->start_time / static_cast<double>(AV_TIME_BASE);

		//---------------------
		// Video
		//---------------------

		// init video codec
		video_stream_index = av_find_best_stream(pFormatContext, AVMEDIA_TYPE_VIDEO, -1, -1, &pVCodec, 0);
		
		if (video_stream_index < 0) {
			return FFMpegException_InitFailed;
		}

		pVideoStream = pFormatContext->streams[video_stream_index];
		pVCodecParameters = pVideoStream->codecpar;
		
		if(options.VideoCodecValid()) {
			pVCodec = options.pVideoCodec;
		}

#ifdef HW_DECODE
        hw_type = static_cast<AVHWDeviceType>(options.flag & FFMpegFlag_HWDeviceMask);
		bHWDecode = hw_type != AV_HWDEVICE_TYPE_NONE;

        if (bHWDecode) {
            // update pixel format
            pAdapter = options.adapterFactory(hw_type, nullptr);
            // A caller's explicit decoder override takes precedence over automatic
            // platform decoder selection, as it does on Windows.
            if (!options.VideoCodecValid()) pVCodec = pAdapter->SelectDecoder(pVCodec);
            hw_pix_fmt = pAdapter->PixelFormat(pVCodec);
            if (hw_pix_fmt == AV_PIX_FMT_NONE && !pAdapter->OwnsDecoderContext())
                hw_pix_fmt = hw_getPixelFormat(pVCodec, hw_type);

            if (hw_pix_fmt == AV_PIX_FMT_NONE) {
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

        if (init_videoCodecContext(&pVCodecContext, &VCodecCtxQpaque) != 0) {
            if (!bHWDecode) return FFMpegException_InitFailed;
            if (pAdapter) pAdapter->ReleaseDecoder(pVCodecContext);
            avcodec_free_context(&pVCodecContext);
            av_buffer_unref(&hw_device_ctx);
            bHWDecode = bCopyToTexture = false;
            hw_type = AV_HWDEVICE_TYPE_NONE;
            VCodecCtxQpaque.hw_pix_fmt = AV_PIX_FMT_NONE;
            pVCodec = options.VideoCodecValid() ? options.pVideoCodec
                : avcodec_find_decoder(pVCodecParameters->codec_id);
            if (init_videoCodecContext(&pVCodecContext, &VCodecCtxQpaque) != 0)
                return FFMpegException_InitFailed;
        }

        // will create default adapter if not support or in software mode
        pAdapter = options.adapterFactory(hw_type, hw_getDeviceContext());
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
			//throw FFMpegException_InitFailed;
			bNoAudio = true;
		}

		if (!bNoAudio) {
			pAudioStream = pFormatContext->streams[audio_stream_index];
			pACodecParameters = pAudioStream->codecpar;

			if (options.AudioCodecValid()) {
				pACodec = options.pAudioCodec;
			}

			pACodecContext = avcodec_alloc_context3(pACodec);
			if (!pACodecContext) {
				return FFMpegException_InitFailed;
			}

			if (avcodec_parameters_to_context(pACodecContext, pACodecParameters) < 0) {
				return FFMpegException_InitFailed;
			}

			if (avcodec_open2(pACodecContext, pACodec, nullptr) < 0) {
				return FFMpegException_InitFailed;
			}
		}		

		// init others
		pVFrame = av_frame_alloc();
		if (!pVFrame) { return FFMpegException_InitFailed; }

		pAFrame = av_frame_alloc();
		if (!pAFrame) { return FFMpegException_InitFailed; }

		pVLastFrame = av_frame_alloc();
		if (!pVLastFrame) { return FFMpegException_InitFailed; }

#ifdef AUDIO_TEMPO
		pAFilterFrame = av_frame_alloc();
		if (!pAFilterFrame) { return FFMpegException_InitFailed; }
#endif //  AUDIO_TEMPO

#ifdef HW_DECODE
		if (bHWDecode) {
			pSWFrame = av_frame_alloc();
			if (!pSWFrame) { return FFMpegException_InitFailed; }
		}
#endif // HW_DECODE

		pPacket = av_packet_alloc();
		if (!pPacket) { return FFMpegException_InitFailed; }

		pVPacket = av_packet_alloc();
		if (!pVPacket) { return FFMpegException_InitFailed; }

		pAPacket = av_packet_alloc();
		if (!pAPacket) { return FFMpegException_InitFailed; }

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
        if (frameCount == 0
            && pVideoStream->avg_frame_rate.num != 0 && pVideoStream->avg_frame_rate.den != 0) {
            frameCount = static_cast<int64_t>(totalTime * av_q2d(pVideoStream->avg_frame_rate));
        }
#pragma endregion

#pragma region AudioInit	
		if (!bNoAudio) {
			// init SDL audio
			audio_buf = new uint8_t [AUDIO_BUFFER_SIZE];
			memset(audio_buf, 0, AUDIO_BUFFER_SIZE);

            av_channel_layout_default(&targetChannelLayout, TARGET_CHANNEL_NUMBER);
            set_audioTempo(ATEMPO_DEFAULT);
		}
#pragma endregion

		return 0;
	}

	// ------------------------------------
	// Seek
	// ------------------------------------

	inline double get_protectedTimeInSecond(const int64_t ms) const {
		const auto protectedTimeInMs = Range(ms, static_cast<int64_t>(0), totalTimeInMs);
		const auto protectedTimeInSecond = protectedTimeInMs / 1000.0;

		return protectedTimeInSecond;
	}

	inline int64_t get_protectedTimeStamp(const int64_t ms, const int flags = SeekFlags) const {
        // Negative flags select avformat_seek_file; inspect the actual flag bits.
        const int seekFlags = flags < 0 ? -flags : flags;
		// seek by byte, do nothing
		// If flags contain AVSEEK_FLAG_BYTE, then all timestamps are in bytes and are the file position
		// (this may not be supported by all demuxers).
		if ((seekFlags & AVSEEK_FLAG_BYTE) == AVSEEK_FLAG_BYTE) {
			return ms;
		}

		// seek by frame, do conversion
		// If flags contain AVSEEK_FLAG_FRAME, then all timestamps are in frames in the stream with stream_index
		// (this may not be supported by all demuxers).
		if ((seekFlags & AVSEEK_FLAG_FRAME) == AVSEEK_FLAG_FRAME) {
			const auto protectedTimeStamp = static_cast<double>(get_protectedTimeInSecond(ms) + timelineOriginSeconds) / av_q2d(pVideoStream->time_base);

			return static_cast<int64_t>(protectedTimeStamp);
		}

		// default
		// all timestamps are in units of the stream selected by stream_index or if stream_index is -1, in AV_TIME_BASE units
		// av_rescale_q(int64_t(ms * 1000.0), time_base_q, pFormatContext->streams[stream_index]->time_base);
		const auto protectedTimeStamp = static_cast<double>(get_protectedTimeInSecond(ms) + timelineOriginSeconds) / av_q2d(pVideoStream->time_base);

		return static_cast<int64_t>(protectedTimeStamp);
	}

	inline int seekFrame(AVFormatContext* pFormatContext, const int stream_index, const int64_t ms = 0, const int flags = SeekFlags) const {
		// input second
		const auto seek_target = get_protectedTimeStamp(ms, flags);

		int response = flags >= 0
			? av_seek_frame(pFormatContext, stream_index,
				seek_target,
				flags)
			: avformat_seek_file(pFormatContext, stream_index,
				seek_target, seek_target, seek_target,
				-1 * flags);

		// https://stackoverflow.com/questions/45526098/repeating-ffmpeg-stream-libavcodec-libavformat
		// avio_seek(pFormatContext->pb, 0, SEEK_SET);

		return response;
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

			TempFrame() {
				pPacket = av_packet_alloc();
				if (!pPacket) { return; }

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

		const TempFrame frames;
		if (!frames.bValid) { return -1; }

		this->bSeeking = true;
		this->seekingTargetPts = targetPts;

		//how many packet processed
		//int count = 0;

		int response = 0;

		while (av_read_frame(pFormatContext, frames.pPacket) >= 0) {
			// if it's the video stream
			if (frames.pPacket->stream_index == video_stream_index) {
				// decode
				response = avcodec_send_packet(pCodecContext, frames.pPacket);

				if (response < 0 && response != AVERROR(EAGAIN) && response != AVERROR_EOF) {
#ifdef _DEBUG
					auto err = getErrorStr(response);
#endif // _DEBUG
					av_packet_unref(frames.pPacket);

					break;
				}

				response = decode_vpacket(pCodecContext, frames.pPacket, frames.pFrame, frames.pLastFrame);

				// wait until receive enough packets
                if (response == AVERROR(EAGAIN)) { continue; }
				if (response < 0) { break; }

				// goto target
				if (!bAccurateSeek) { break; }
                if (videoClock > targetPts || NearlyEqualDBL(videoClock, targetPts)) { break; }

				//count++;
			}
#ifdef UPDATE_AUDIOCLOCK_WHEN_SEEKING
            // if it's the audio stream
            if (frames.pPacket->stream_index == audio_stream_index) {
#ifdef DECODE_AUDIO_WHEN_SEEKING
                // main codec
                if (pCodecContext != pVCodecContext) { continue; }

                response = decode_apacket(pCodecContext, frames.pPacket, frames.pFrame, nullptr);

                // wait until receive enough packets
                if (response == AVERROR(EAGAIN)) { continue; }
                if (response < 0) { break; }
#else
                // do not decode packet, just update audio clock
                if (frames.pPacket != nullptr && frames.pPacket->pts != AV_NOPTS_VALUE) {
                    seekingAudioClock = av_q2d(pAudioStream->time_base) * static_cast<double>(frames.pPacket->pts);
                }
#endif
            }
#endif

			av_packet_unref(frames.pPacket);
		}

		this->bSeeking = false;
        convert_frame(pCodecContext, frames.pLastFrame, callBack);

		av_packet_unref(frames.pPacket);

		return response;
	}

	// ------------------------------------
	// Decode
	// ------------------------------------

	inline int fill_decode(const std::function<int()>& decode, bool discardAudio = false) {
		do {
			int response = decode();

			if (response == QUEUE_WAITING) {
				const int read = fill_queueonce(discardAudio);
				if (read < 0 && read != AVERROR_EOF) return read;
				continue;
			}

			if (response == AVERROR(EAGAIN)) {
				continue;
			}

			return response;
		} while (true);
	}

	inline int fill_queueonce(bool discardAudio = false) {
		std::lock_guard lockHelper(queueLock);
		const auto response = av_read_frame(pFormatContext, pPacket);

		bReadFinish = (response == AVERROR_EOF);

		const bool bStop = videoQueue.readFinish() && audioQueue.readFinish();
		if (bReadFinish && !bStop) {
			videoQueue.stopBlock();
			audioQueue.stopBlock();
		}

		if (response < 0) {
			av_packet_unref(pPacket);
			return response;
		}

		do {
			if (pPacket->stream_index == video_stream_index) {
				videoQueue.put(pPacket);
				break;
			}

			if (!discardAudio && pPacket->stream_index == audio_stream_index) {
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
    inline void convert_hardwareFrame(AVCodecContext* pCodecContext, 
        AVFrame* pFrame, const FrameDataCallBack& callBack) {
        av_frame_unref(pSWFrame);

        if (pFrame->format == hw_pix_fmt) {
            /* retrieve data from GPU to CPU */
            if (av_hwframe_transfer_data(pSWFrame, pFrame, 0) < 0) {
                //fprintf(stderr, "Error transferring the data to system memory\n");
                throw FFMpegException(FFMpegException_HWDecodeFailed);
            }

            av_frame_unref(pFrame);
            av_frame_move_ref(pFrame, pSWFrame);
        }
    }
    
    // Convert a bitmap frame to the requested output pixel format.
    inline void convert_bitmapFrame(AVCodecContext* pCodecContext, 
        AVFrame* pFrame, const FrameDataCallBack& callBack) {
        // DWORD row alignment also preserves the Windows BGR24 bitmap contract.
        const auto size = av_image_get_buffer_size(options.outputFormat, pFrame->width, pFrame->height, 4);
        if (size < 0) throw FFMpegException(FFMpegException_DecodeFailed);
        if (size != num_bytes) {
            auto buffer = std::make_unique<uint8_t[]>(size);
            delete[] pConvertedFrameBuffer;
            pConvertedFrameBuffer = buffer.release();
            num_bytes = size;
        }
        swsContext = sws_getCachedContext(swsContext, pFrame->width, pFrame->height,
            static_cast<AVPixelFormat>(pFrame->format), pFrame->width, pFrame->height,
            options.outputFormat, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!swsContext) throw FFMpegException(FFMpegException_DecodeFailed);
        uint8_t* output[4] = {};
        int strides[4] = {};
        if (av_image_fill_arrays(output, strides, pConvertedFrameBuffer,
                options.outputFormat, pFrame->width, pFrame->height, 4) < 0)
            throw FFMpegException(FFMpegException_DecodeFailed);
        sws_scale(swsContext, pFrame->data, pFrame->linesize, 0, pFrame->height, output, strides);
        callBack(output[0], strides[0], pFrame->height);
    }

	inline void convert_frame(AVCodecContext* pCodecContext, 
        AVFrame* pFrame, const FrameDataCallBack& callBack) {
        // data invalid, do not trigger callback, in case of get a black frame
        if (!pFrame->data[0]) {
#if defined(__ANDROID__) && defined(HW_DECODE)
            // Surface output stores the MediaCodec render buffer in data[3].
            if (!(bHWDecode && bCopyToTexture && pFrame->format == AV_PIX_FMT_MEDIACODEC && pFrame->data[3])) return;
#elif defined(__APPLE__) && defined(HW_DECODE)
            // VideoToolbox keeps its CVPixelBuffer in data[3] for hardware transfer.
            if (!(bHWDecode && pFrame->format == AV_PIX_FMT_VIDEOTOOLBOX && pFrame->data[3])) return;
#else
            return;
#endif
        }

#ifdef HW_DECODE
		if (bHWDecode) {
            if (bCopyToTexture) { 
                pAdapter->convert_textureFrame(pCodecContext, pFrame, callBack);
                av_frame_unref(pFrame); 

                return;
            }
            
            convert_hardwareFrame(pCodecContext, pFrame, callBack);
		}
#endif // HW_DECODE

        convert_bitmapFrame(pCodecContext, pFrame, callBack);
		av_frame_unref(pFrame);
	}

	inline int decode_frame(const FrameDataCallBack& callBack, bool synchronize) {
		SyncState syncState;

		do {
			// calc delay
			syncState = synchronize ? get_syncState() : SyncState::SYNC_SYNC;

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

        convert_frame(pVCodecContext, pVLastFrame, callBack);

		return 0;
	}

	// Drain
	// https://ffmpeg.org/doxygen/5.0/group__lavc__encdec.html
	// End of stream situations. These require "flushing" (aka draining) the codec, as the codec might buffer multiple frames or packets internally for performance or out of necessity (consider B-frames). This is handled as follows:
	// - Instead of valid input, send NULL to the avcodec_send_packet() (decoding) or avcodec_send_frame() (encoding) functions. This will enter draining mode.
	// - Call avcodec_receive_frame() (decoding) or avcodec_receive_packet() (encoding) in a loop until AVERROR_EOF is returned. The functions will not return AVERROR(EAGAIN), unless you forgot to enter draining mode.
	// - Before decoding can be resumed again, the codec has to be reset with avcodec_flush_buffers().

	using Decoder = int(FFMpeg::*)(AVCodecContext*, const AVPacket*, AVFrame*, AVFrame*);

	// pFrame: frame to receive data
	// pLastFrame: frame to ref latest updated pFrame
	// This function will handle the av_packet_unref
	inline int decode_frameCore(bool& bFinishState, bool& bSendEAgain,
		const bool& bBlockState, PacketQueue& queue,
		AVCodecContext* pCodecContext, AVPacket* pPacket, AVFrame* pFrame, AVFrame* pLastFrame,
		Decoder decoder) {
		int bRespond = true;

		if (!bSendEAgain) {
			bRespond = queue.get(pPacket, bBlockState);

			if (bRespond == QUEUE_WAITING) {
				return QUEUE_WAITING;
			}
		}

		const auto bNoPacket = bRespond == false;
		const auto pInputPacket = !bNoPacket ? pPacket : nullptr;

		// Supply raw packet data as input to a decoder
		// https://ffmpeg.org/doxygen/trunk/group__lavc__decoding.html#ga58bc4bf1e0ac59e27362597e467efff3
		int response = avcodec_send_packet(pCodecContext, pInputPacket);
		bSendEAgain = (response == AVERROR(EAGAIN));

		if (response < 0 && !bSendEAgain && response != AVERROR_EOF) {
			av_packet_unref(pPacket);
			return response;
		}

		response = (this->*decoder)(pCodecContext, pInputPacket, pFrame, pLastFrame);

		bFinishState = (response == AVERROR_EOF);

		// won't release if current packed didn't use
		if (!bSendEAgain) {
			av_packet_unref(pPacket);
		}

		if (bFinishState) {
			return END_OF_QUEUE;
		}

		return response;
	}

	inline int decode_videoFrame(AVFrame* pLastFrame) {
		return decode_frameCore(bVideoFinish, bVideoSendEAgain,
			false, videoQueue,
			pVCodecContext, pVPacket, pVFrame, pLastFrame
			, &FFMpeg::decode_vpacket);
	}

	inline int decode_audioFrame() {
		return decode_frameCore(bAudioFinish, bAudioSendEAgain,
			!bReadFinish && !bAudioCallbackPause, audioQueue,
			pACodecContext, pAPacket, pAFrame, nullptr,
			&FFMpeg::decode_apacket);
	}

	// This function will handle the av_frame_unref
	// av_packet_unref is handled by caller
	inline int decode_vpacket(AVCodecContext* pVCodecContext, const AVPacket* pVPacket,
		AVFrame* pFrame, AVFrame* pLastFrame) {
		// Return decoded output data (into a frame) from a decoder
		// https://ffmpeg.org/doxygen/trunk/group__lavc__decoding.html#ga11e6542c4e66d3028668788a1a74217c
		int response = avcodec_receive_frame(pVCodecContext, pFrame);

		if (response == AVERROR(EAGAIN) || response == AVERROR_EOF) {
			av_frame_unref(pFrame);
			return response;
		}

		if (response < 0) {
			av_frame_unref(pFrame);
			return response;
		}

        videoPts = sourceVideoPts(pFrame, videoClock);
        if (seekClockPending && pVCodecContext == this->pVCodecContext
            && pFrame->best_effort_timestamp != AV_NOPTS_VALUE) {
            reset_sync(videoPts);
            seekClockPending = false;
        }

#ifdef _CONSOLE
		if (bJumped) {
			printf("Cur video pts: %f\n", videoPts);
		}
#endif
		videoPts = synchronize_video(pFrame, videoPts, videoClock);

#ifdef _CONSOLE
		if (bJumped) {
			printf("Cur synced video pts: %f\n", videoPts);
		}
#endif

		// update laset frame by moving ref
		if (!bSeeking || (bSeeking && (videoClock >= seekingTargetPts))) {
			av_frame_unref(pLastFrame);
			av_frame_move_ref(pLastFrame, pFrame);
		}

		av_frame_unref(pFrame);

		return response;
	}

	// This function will handle the av_frame_unref
	// av_packet_unref is handled by caller
	// return the decoded audio data length when success
	//https://github.com/brookicv/FFMPEG-study/blob/master/FFmpeg-playAudio.cpp
	inline int decode_apacket(AVCodecContext* pACodecContext, const AVPacket* pAPacket,
		AVFrame* pFrame, AVFrame* pLastFrame) {
		int response = avcodec_receive_frame(pACodecContext, pFrame);

		if (response == AVERROR(EAGAIN)) {
			av_frame_unref(pFrame);
			return response;
		}

		if (response < 0 && response != AVERROR_EOF) {
			av_frame_unref(pFrame);
			return response;
		}

		const bool decoderEnd = response == AVERROR_EOF;
        if (!decoderEnd && !audioTimestampAnchored) {
            if (!audioClockStarted) {
                audioClock = audioDiscardBefore;
                audioClockStarted = true;
            }
            if (pFrame->best_effort_timestamp != AV_NOPTS_VALUE) {
                // A missing first PTS must not prevent a later frame anchoring the clock.
                // Subtract the input time still buffered in the filter and resampler.
                audioClock = pFrame->best_effort_timestamp * av_q2d(pAudioStream->time_base)
                    - timelineOriginSeconds - audioUnanchoredDelay;
                audioTimestampAnchored = true;
                if (seekClockPending) {
                    reset_sync(audioClock);
                    seekClockPending = false;
                }
            } else {
                audioUnanchoredDelay += static_cast<double>(pFrame->nb_samples) / pFrame->sample_rate;
            }
        }

		// frame to process
		auto pBaseFrame = pFrame;
		int totalAudioSize = 0;

		// Submit the decoded frame first, then collect all available filter output.
#ifdef AUDIO_TEMPO
		pBaseFrame = pAFilterFrame;
		if (!audioFilterDraining) {
			response = av_buffersrc_add_frame_flags(buffersrc_ctx,
				decoderEnd ? nullptr : pFrame, AV_BUFFERSRC_FLAG_KEEP_REF);

			if (response < 0) {
				av_frame_unref(pFrame);
				return response;
			}
			audioFilterDraining = decoderEnd;
		}
#endif // AUDIO_TEMPO

		while (true) {
#ifdef AUDIO_TEMPO
			response = av_buffersink_get_frame(buffersink_ctx, pAFilterFrame);
			if (response == AVERROR(EAGAIN)) { break; }
			const bool end = response == AVERROR_EOF;
			if (response < 0 && !end) {
				av_frame_unref(pAFilterFrame);
				av_frame_unref(pFrame);
				return response;
			}
#else
			const bool end = decoderEnd;
#endif // AUDIO_TEMPO
			if (end && !swrContext) { break; }

			// update context to avoid crash
			if (!end && bUpdateSwr) {
				init_swrContext(&pBaseFrame->ch_layout,
					static_cast<AVSampleFormat>(pBaseFrame->format),
					pBaseFrame->sample_rate);
			}

			const auto channels = targetChannelLayout.nb_channels;
			const auto pcm_bytes = channels * av_get_bytes_per_sample(TARGET_SAMPLE_FORMAT);
			const int dst_nb_samples = end ? 4096 : swr_get_out_samples(swrContext, pBaseFrame->nb_samples);
			if (dst_nb_samples < 0 || dst_nb_samples > (INT_MAX - totalAudioSize) / pcm_bytes) {
				av_frame_unref(pBaseFrame);
				av_frame_unref(pFrame);
				return AVERROR(EINVAL);
			}
			const int required = (std::max)(totalAudioSize + dst_nb_samples * pcm_bytes, 4);
			if (required > audio_buf_capacity) {
				auto next = std::make_unique<uint8_t[]>(required);
				std::memcpy(next.get(), audio_buf, totalAudioSize);
				delete[] audio_buf;
				audio_buf = next.release();
				audio_buf_capacity = required;
			}

			// Append each output block; flush remaining resampler samples at filter EOF.
			auto pOutput = audio_buf + totalAudioSize;
			const int nb = swr_convert(swrContext, &pOutput, dst_nb_samples,
				end ? nullptr : pBaseFrame->extended_data, end ? 0 : pBaseFrame->nb_samples);
#ifdef AUDIO_TEMPO
			av_frame_unref(pAFilterFrame);
#endif // AUDIO_TEMPO
			if (nb < 0) {
				av_frame_unref(pFrame);
				return nb;
			}
			if (nb == 0 && end) { break; }

			const auto audioSize = channels * nb * av_get_bytes_per_sample(TARGET_SAMPLE_FORMAT);
			const auto clockOffset = static_cast<double>(nb) * atempo / TARGET_SAMPLE_RATE;
			const double blockPts = audioClock;
			if (totalAudioSize == 0) { audioPts = blockPts; }
			audioClock += clockOffset;
            if (!audioTimestampAnchored) audioUnanchoredDelay -= clockOffset;

#ifdef UPDATE_AUDIOCLOCK_WHEN_SEEKING
			prevAudioClockOffset = clockOffset;
#endif
			const double step = static_cast<double>(atempo) / TARGET_SAMPLE_RATE;
			const int discard = audioDiscardEnabled
                ? static_cast<int>(Range(std::ceil((audioDiscardBefore - blockPts) / step),
                    0.0, static_cast<double>(nb))) : 0;
			const int bytes = audioSize - discard * pcm_bytes;
			if (discard) {
				std::memmove(pOutput, pOutput + discard * pcm_bytes, bytes);
				if (totalAudioSize == 0) { audioPts += discard * step; }
			}
			totalAudioSize += bytes;
#ifndef AUDIO_TEMPO
			if (!end) { break; }
#endif
		}

#ifdef AUDIO_TEMPO
		av_frame_unref(pAFilterFrame);
#endif // AUDIO_TEMPO
		av_frame_unref(pFrame);
		if (totalAudioSize > 0) { return totalAudioSize; }
		return response == 0 ? AVERROR(EAGAIN) : response;
	}

	// ------------------------------------
	// Synchronize
	// ------------------------------------

	inline double synchronize_video(const AVFrame* pVFrame, double videoPts, double& videoClock) const {		
        // Missing PTS was resolved by sourceVideoPts. Zero is a valid keyframe timestamp.
        videoClock = videoPts;

		double frameDelay = av_q2d(pVideoStream->time_base);
		frameDelay += pVFrame->repeat_pict * (frameDelay * 0.5);

		videoClock += frameDelay;

		return videoPts;
	}

	inline double get_externalClock() {
        if (externalTimer == 0) externalTimer = get_curTime();
        return externalPosition + (bPause ? 0.0 : (get_curTime() - externalTimer) * atempo);
    }

    inline double get_audioClock() {
        if (!pAudioStream) return audioClock;
        // Only interpolate through audio actually submitted in this callback.
        // Decoded-but-buffered PCM and an unfilled EOF/starvation tail are not played.
        const double submitted = (std::max)(0.0, audioOutputClock - audioCallbackStartPts);
        const double elapsed = bPause ? 0.0
            : (std::max)(0.0, get_curTime() - audioCallbackStartTimer);
        return audioCallbackStartPts + (std::min)(elapsed * audioCallbackTempo, submitted);
    }

	inline SyncState get_syncState() {
		auto delay = videoPts - frameLastPts;

		if (delay <= 0 || delay >= 1) {
			delay = frameLastDelay;
		}

		frameLastPts = videoPts;
		frameLastDelay = delay;

#ifdef _EXTERNAL_CLOCK_SYNC
		auto syncClock = get_externalClock();
#else
		auto syncClock = !bNoAudio
			? get_audioClock()
			: get_externalClock();
#endif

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

		frameLastPts = 0;
		frameLastDelay = 40e-3;

		reset_pausePts();
		audioOutputClock = audioCallbackStartPts = targetPts;
        audioCallbackTempo = atempo;
        audioCallbackStartTimer = get_curTime();
	}

	inline void reset_finishState() {
		bReadFinish = false;
		bAudioFinish = false;
		bVideoFinish = false;
		bVideoSendEAgain = bAudioSendEAgain = false;
		bFinish = false;
	}

	static inline double get_curTime() {
		return static_cast<double>(av_gettime_relative()) / 1000000.0;
	}

	static inline double get_ptsMS(const AVPacket* pPacket, const AVStream* pStream) {
		return static_cast<double>(pPacket->pts) * av_q2d(pStream->time_base) * 1000;
	}

	static inline double get_dtsMS(const AVPacket* pPacket, const AVStream* pStream) {
		return static_cast<double>(pPacket->dts) * av_q2d(pStream->time_base) * 1000;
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

    int receiveQueuedVideo(AVCodecContext* codec, const AVPacket*, AVFrame*, AVFrame* output) {
        av_frame_unref(output);
        return avcodec_receive_frame(codec, output);
    }

    int readVideoSlot(AVFrame* frame, bool preview) {
        bool finished = false;
        return fill_decode([&] {
            if (interruptVideo.load()) return AVERROR_EXIT;
            return decode_frameCore(finished, bVideoSendEAgain, false, videoQueue,
                pVCodecContext, pVPacket, pVFrame, frame, &FFMpeg::receiveQueuedVideo);
        }, preview);
    }

public:
    struct VideoTiming {
        double pts;      // Seconds relative to the stream origin; NaN if unavailable.
        double duration;
    };

    enum class VideoAction { wait, skip, display };

    void interruptVideoRead(bool interrupt) { interruptVideo = interrupt; }
    void pauseForVideoPreroll(bool pending) { openingFrame = pending; }

    int readVideoSlot(AVFrame* frame, VideoTiming& timing, bool preview) {
        bool finished = false;
        const int result = fill_decode([&] {
            if (interruptVideo.load()) return AVERROR_EXIT;
            return decode_frameCore(finished, bVideoSendEAgain, false, videoQueue,
                pVCodecContext, pVPacket, pVFrame, frame, &FFMpeg::receiveQueuedVideo);
        }, preview);
        if (result >= 0) {
            // The slot owns the decoder output, including pts, pkt_dts and best_effort_timestamp.
            const auto timestamp = frame->best_effort_timestamp != AV_NOPTS_VALUE
                ? frame->best_effort_timestamp : frame->pts;
            timing.pts = timestamp == AV_NOPTS_VALUE ? std::numeric_limits<double>::quiet_NaN()
                : timestamp * av_q2d(pVideoStream->time_base) - timelineOriginSeconds;
            const auto rate = pVideoStream->avg_frame_rate;
            timing.duration = frame->duration > 0 ? frame->duration * av_q2d(pVideoStream->time_base)
                : rate.num > 0 && rate.den > 0 ? av_q2d(av_inv_q(rate)) : 0.04;
        }
        return result;
    }

    template<class Schedule>
    VideoAction consumeVideoSlot(AVFrame* frame, const VideoTiming& timing, bool preview,
                                 bool waitForLock, double fallback, Schedule schedule) {
        if (waitForLock) SDL_AtomicLock(&audioLock);
        else if (!SDL_AtomicTryLock(&audioLock)) return VideoAction::wait;
        struct Unlock {
            SDL_SpinLock* lock;
            ~Unlock() { SDL_AtomicUnlock(lock); }
        } unlock{&audioLock};
        const double pts = std::isnan(timing.pts) ? (preview ? fallback : videoClock) : timing.pts;
#ifdef _EXTERNAL_CLOCK_SYNC
        const double master = get_externalClock();
#else
        const double master = bNoAudio ? get_externalClock() : get_audioClock();
#endif
        const auto action = schedule(pts, seekClockPending ? pts : master);
        if (action == VideoAction::wait || (preview && action == VideoAction::skip)) return action;
        if (seekClockPending && !std::isnan(timing.pts)) {
            reset_sync(pts);
            seekClockPending = false;
        }
        videoPts = pts;
        videoClock = pts + timing.duration;
        if (preview) { audioPts = pts; audioClock = videoClock; }
        if (action == VideoAction::display) {
            av_frame_unref(pVLastFrame);
            av_frame_move_ref(pVLastFrame, frame);
        }
        return action;
    }

    void deliverVideoSlot(const FrameDataCallBack& callback) {
        convert_frame(pVCodecContext, pVLastFrame, callback);
    }

    void finishVideoSlots() {
        SpinLockHelper lock(&audioLock);
        bVideoFinish = true;
        bFinish = bReadFinish.load();
    }

    bool holdingPreviewImage() const { return heldPreviewImage; }

private:
    double sourceVideoPts(const AVFrame* frame, double clock) const {
        return frame->best_effort_timestamp == AV_NOPTS_VALUE ? clock
            : static_cast<double>(frame->best_effort_timestamp) * av_q2d(pVideoStream->time_base)
                - timelineOriginSeconds;
    }

    void cancelVideoJobs() {
        if (!videoWorker || !videoWorker->count) {
            openingFrame = false;
            return;
        }
        interruptVideo = true;
        videoWorker->discard();
        interruptVideo = false;
        openingFrame = false;
    }

    void queuePlaybackFrames() {
        while (videoWorker->count < videoWorker->slots.size()) {
            videoWorker->submit([this](AVFrame* frame) { return readVideoSlot(frame, false); });
        }
    }

    int presentQueuedVideo(const FrameDataCallBack& callback, bool synchronize, bool wait) {
        auto& queue = *videoWorker;
        if (!openingFrame) {
            const int loop = handleLoop();
            if (loop < 0 || bFinish) return loop;
            queuePlaybackFrames();
        }
        while (queue.count) {
            auto& slot = queue.slots[queue.head];
            if (!wait && slot.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return 0;
            if (wait) slot.result.wait();

            SyncState sync = SyncState::SYNC_SYNC;
            int result;
            {
                if (wait) SDL_AtomicLock(&audioLock);
                else if (!SDL_AtomicTryLock(&audioLock)) return 0;
                struct Unlock {
                    SDL_SpinLock* lock;
                    ~Unlock() { SDL_AtomicUnlock(lock); }
                } unlock{&audioLock};
                if (!openingFrame && synchronize) sync = get_syncState();
                if (sync == SyncState::SYNC_VIDEOFASTER) return 0;
                result = slot.result.get();
                if (result >= 0 && openingFrame && !openingPreview) {
                    // Legacy non-accurate open only seeks. Leave the first playback frame in its slot.
                    openingFrame = false;
                    return 0;
                }
                if (result >= 0) {
                    if (openingFrame) {
                        videoPts = openingPts;
                        videoClock = openingNextClock;
                        audioPts = videoPts;
                        audioClock = videoClock;
                    } else {
                        if (seekClockPending && slot.frame->best_effort_timestamp != AV_NOPTS_VALUE) {
                            const double pts = slot.frame->best_effort_timestamp * av_q2d(pVideoStream->time_base)
                                - timelineOriginSeconds;
                            reset_sync(pts);
                            seekClockPending = false;
                        }
                        videoPts = synchronize_video(slot.frame, sourceVideoPts(slot.frame, videoClock), videoClock);
                    }
                    av_frame_unref(pVLastFrame);
                    av_frame_move_ref(pVLastFrame, slot.frame);
                }
                queue.pop();
                if (result == AVERROR_EOF && !openingFrame) {
                    bVideoFinish = true;
                    bFinish = bReadFinish.load();
                }
            }
            if (result == AVERROR(EAGAIN)) {
                if (openingFrame) {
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
            if (sync == SyncState::SYNC_CLOCKFASTER) {
                av_frame_unref(pVLastFrame);
                continue;
            }
            const bool wasOpening = openingFrame;
            const bool rewind = wasOpening && rewindAfterOpeningFrame;
            const unsigned char* pixels = nullptr;
            int stride = 0, height = 0;
            bool updated = false;
            convert_frame(pVCodecContext, pVLastFrame, [&](const unsigned char* data, int pitch, int rows) {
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
            openingFrame = false;
            if (updated) callback(pixels, stride, height);
            if (rewind) return set_videoPosition(0, SeekFlags);
            return 0;
        }
        return 0;
    }

    void queueOpeningFrame() {
        videoWorker->submit([this](AVFrame* frame) {
            if (!openingPreview) return readVideoSlot(frame, false);
            for (;;) {
                const int result = readVideoSlot(frame, true);
                if (result < 0) return result;
                openingPts = synchronize_video(frame, sourceVideoPts(frame, openingNextClock), openingNextClock);
                if (!accurateOpening || openingNextClock >= openingTarget || NearlyEqualDBL(openingNextClock, openingTarget))
                    return 0;
            }
        });
    }

public:
    int startVideoPlayback(int64_t ms, bool accurate) {
        if (!videoWorker) videoWorker = std::make_unique<VideoDecodeQueue>();
        else cancelVideoJobs();
        const bool single = get_videoFrameCount() == 1;
        ms = (std::max)(int64_t{0}, ms);
        if (!single) {
            const int result = set_videoPosition(ms, SeekFlags);
            if (result < 0) return result;
        }
        openingPreview = accurate || single;
        accurateOpening = !single;
        openingTarget = static_cast<double>(ms) / 1000.0;
        openingNextClock = videoClock;
        rewindAfterOpeningFrame = !single && ms == 0;
        openingFrame = true;
        queueOpeningFrame();
        return 0;
    }

    bool firstFramePending() const { return openingFrame; }

    int waitForFirstFrame(const FrameDataCallBack& callback) {
        return openingFrame ? presentQueuedVideo(callback, false, true) : 0;
    }

private:
    FFMpeg() = default;
public:
    FFMpeg(const FFMpeg&) = delete;
    FFMpeg& operator=(const FFMpeg&) = delete;
    //Load from file
	explicit FFMpeg(const std::string& filePath, const FFMpegOptions& opt = FFMpegOptions()) : FFMpeg() {
		bFromMem = false;
		this->options = opt;

		if(!init_formatContext(&pFormatContext, filePath.c_str())) {
			throw FFMpegException(FFMpegException_InitFailed);
		}

		if (const auto ret = init_general(); ret != 0) { throw FFMpegException(ret); }
	}

    explicit FFMpeg(const std::wstring& filePath, const FFMpegOptions& opt = FFMpegOptions())
        : FFMpeg(to_byte_string(filePath, CP_UTF8), opt) {}

	//Load from memory
	//https://blog.csdn.net/leixiaohua1020/article/details/12980423
	FFMpeg(unsigned char* pBuffer, const size_t bfSz, const FFMpegOptions& opt = FFMpegOptions()) : FFMpeg() {
		bFromMem = true;
		this->options = opt;

		if (!init_formatContext(&pFormatContext, &pAvioContext, &pMemView, pBuffer, bfSz)) {
			throw FFMpegException(FFMpegException_InitFailed);
		}

		if (const auto ret = init_general(); ret != 0) { throw FFMpegException(ret); }
	}

	~FFMpeg() {
        interruptVideo = true;
        videoWorker.reset();
		bExit = true;

		//Wait for callback finish
		bAudioCallbackPause = true;

		SDL_AtomicLock(&audioLock);

		// must be flushed before free the context
		audioQueue.flush();
		videoQueue.flush();

		// flush will restart queue and may cause deadlock
		// so pause again here
		// as call destructor directly is UB
		audioQueue.pause();
		videoQueue.pause();

		delete[] audio_buf;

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
            pAdapter->ReleaseDecoder(pVCodecContext);
            pAdapter->ReleaseDecoder(pVGetCodecContext);
        }
        
        avcodec_free_context(&pVCodecContext);
		avcodec_free_context(&pVGetCodecContext);
		avcodec_free_context(&pACodecContext);

		avformat_close_input(&pFormatContext);
		avformat_close_input(&pSeekFormatContext);

#ifdef HW_DECODE
		av_buffer_unref(&hw_device_ctx);
#endif // HW_DECODE		

		if (bFromMem) {
			delete pMemView;
			pMemView = nullptr;
			delete pSeekMemView;
			pSeekMemView = nullptr;

            if (pAvioContext) av_freep(&pAvioContext->buffer);
            if (pSeekAvioContext) av_freep(&pSeekAvioContext->buffer);
            avio_context_free(&pAvioContext);
            avio_context_free(&pSeekAvioContext);
		}

		delete[] pConvertedFrameBuffer;

		SDL_AtomicUnlock(&audioLock);
	}

	// ------------------------------------
	// Pause
	// ------------------------------------

	inline bool get_pause() const {
		return this->bPause;
	}

	inline void set_pause(const bool bPause, const bool bUpdatePts = true) {
        SpinLockHelper lockHelper(&audioLock);
        if (this->bPause == bPause) return;
        if (!bUpdatePts) { this->bPause = bPause; return; }
        externalPosition = get_externalClock();
        externalTimer = get_curTime();
        audioCallbackStartPts = get_audioClock();
        audioCallbackStartTimer = get_curTime();
        this->bPause = bPause;
        if (bPause) pausePts = get_curTime();
        else unPausePts = get_curTime();
    }

	inline double get_pausedTime(bool bReset = true) {
		const auto pausedTime = unPausePts - pausePts;
		reset_pausePts();

		return pausedTime;
	}

	inline void reset_pausePts() {
		pausePts = 0;
		unPausePts = 0;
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
		if (bFromMem == false) {
			return nullptr;
		}

		if (pMemView == nullptr) {
			return nullptr;
		}

		const auto pSrc = pMemView->getSrc();

		return pSrc;
	}

	inline int64_t get_videoPosition() const {
		return static_cast<int64_t>(videoPts * 1000);
	}

	inline int64_t get_videoDuration() const {
		return totalTimeInMs;
	}

    inline int64_t get_videoFrameCount() const {
        return frameCount;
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
		int steam_index = -1;

		if (video_stream_index >= 0) { steam_index = video_stream_index; }
		else if (audio_stream_index >= 0) { steam_index = audio_stream_index; }

		return steam_index;
	}

	// seek to given time stamp
	// call goto_videoPosition to next valid frame if needed
	inline int set_videoPosition(int64_t ms = 0, const int flags = SeekFlags) {
        cancelVideoJobs();
        SpinLockHelper lockHelper(&audioLock);
        const int steam_index = get_streamIndex();
        if (steam_index == -1) { return -1; }

        const int seekFlags = flags < 0 ? -flags : flags;
        const bool byteSeek = (seekFlags & AVSEEK_FLAG_BYTE) != 0;
        if (!byteSeek) ms = Range(ms, static_cast<int64_t>(0), get_videoDuration());
        // A byte offset has no known time. Anchor it to the first decoded PTS.
        const double targetPts = byteSeek ? 0.0 : static_cast<double>(ms) / 1000.0;

		int response = seekFrame(pFormatContext, steam_index, ms, flags);

		if (response < 0) { return response; }

		if (video_stream_index >= 0) {
			videoQueue.flush();
            gpu_flushCodecAndWait(pVCodecContext);
		}

		if (audio_stream_index >= 0) {
			audioQueue.flush();
			avcodec_flush_buffers(pACodecContext);
		}

        audio_buf_size = audio_buf_index = 0;
        previewFromStart = !byteSeek && ms == 0;
        audioDiscardBefore = targetPts;
        audioDiscardEnabled = !byteSeek;
        seekClockPending = byteSeek;
        audioClockStarted = false;
        audioTimestampAnchored = false;
        audioUnanchoredDelay = 0;
        if (!bNoAudio) update_audioTempo(atempo, true);
        reset_sync(targetPts);
        reset_finishState();

#ifdef _CONSOLE
		bJumped = true;
		auto oldPos = get_videoPosition();

		printf("Cur Video Pts: %f, Cur Clock: %f, Cur Pos: %lld, Jump to MS: %zu\n", videoPts, videoClock, oldPos, ms);
#endif

		return response;
	}

	// call set_videoPosition first to seek to target frame
	// then call this to decode to next valid frame if needed
    inline int goto_videoPosition(const size_t ms, const FrameDataCallBack& callBack) {
        cancelVideoJobs();
        const unsigned char* presented = nullptr;
        int stride = 0, height = 0, response = 0;
        bool updated = false;
        {
            SpinLockHelper lockHelper(&audioLock);
            if (video_stream_index >= 0) videoQueue.flush();
            if (audio_stream_index >= 0) {
                audioQueue.flush();
                avcodec_flush_buffers(pACodecContext);
            }
            response = forwardFrame(pFormatContext, pVCodecContext, ms / 1000.0,
                [&](const unsigned char* data, int pitch, int rows) {
                    presented = data; stride = pitch; height = rows; updated = true;
                });
#ifndef UPDATE_AUDIOCLOCK_WHEN_SEEKING
            audioPts = videoPts;
            audioClock = videoClock;
#else
#ifndef DECODE_AUDIO_WHEN_SEEKING
            audioPts = seekingAudioClock;
            audioClock = seekingAudioClock + prevAudioClockOffset;
#endif
#endif
        }
        if (updated) callBack(presented, stride, height);
        return response;
    }

	// get video frame of given time stamp
	inline int get_videoFrame(const size_t ms, const bool bAccurateSeek, const FrameDataCallBack& callBack) {
		// update context
		if (!pSeekFormatContext) {
			const auto bSuccess = bFromMem
				? init_formatContext(&pSeekFormatContext, &pSeekAvioContext,
					&pSeekMemView, pMemView->getSrc(), pMemView->getSrcSize(),
					pFormatContext->iformat)
				: init_formatContext(&pSeekFormatContext, pFormatContext->url, pFormatContext->iformat);
			if (!bSuccess) { return FFMpegException_InitFailed; }
		}

        if (!pVGetCodecContext ) {
            // force to share context
            const auto sharedHardWareDeviceHelper = HoldHelper{ &bSharedHardWareDevice };
            bSharedHardWareDevice = true;

            if (init_videoCodecContext(&pVGetCodecContext, &VGetCodecCtxQpaque) != 0) {
                return FFMpegException_InitFailed;
            }
		}

        if (!VGetCodecCtxQpaque.hTextureCtx) {
            VGetCodecCtxQpaque.hTextureCtx = pAdapter->AllocContext();
        }

        // copy opaque context
        VGetCodecCtxQpaque.hw_pix_fmt = VCodecCtxQpaque.hw_pix_fmt;
        pAdapter->CopyContext(VCodecCtxQpaque.hTextureCtx, VGetCodecCtxQpaque.hTextureCtx);

		int response = seekFrame(pSeekFormatContext, video_stream_index, ms);

		if (response < 0) {
			return -1;
		}

		// keep current pts & clock
        const auto clockHelper = HoldHelper{ &videoClock };
        const auto ptsHelper = HoldHelper{ &videoPts };

		videoClock = 0;
		videoPts = 0;

        gpu_flushCodecAndWait(pVGetCodecContext);
		response = forwardFrame(pSeekFormatContext, pVGetCodecContext, ms / 1000.0, callBack, bAccurateSeek);

		return response;
	}

    // Shared policy previously implemented in the Windows Fusion wrapper.
    int seek(int64_t ms, int flags, bool accurate, const FrameDataCallBack& callback) {
        if (heldPreviewImage) return 0;
        ms = std::max<int64_t>(ms, 0);
        const bool single = get_videoFrameCount() == 1;
        const int nativeFlags = flags < 0 ? flags : flags & 0xffff;
        int result = single ? 0 : set_videoPosition(ms, nativeFlags);
        if (result < 0) return result;
        if ((!(accurate && !(flags & AVSEEK_FLAG_BYTE)) && !single)
            || (flags & SeekFlag_NoGoto)) return 0;
        result = goto_videoPosition(ms, callback);
        if (result < 0) return result;
        if (ms == 0 && !(flags & SeekFlag_NoRevert) && !single)
            return set_videoPosition(ms, nativeFlags);
        return 0;
    }

	// read next frame and handle loop automatically
    inline int get_nextFrame(const FrameDataCallBack& callBack) {
        return nextFrame(callBack, true, false);
    }

    // The Android binding can step while paused and hold a single-image preview.
    inline int get_nextFrame(const FrameDataCallBack& callBack, bool synchronize) {
        if (!videoWorker) videoWorker = std::make_unique<VideoDecodeQueue>();
        return nextFrame(callBack, synchronize, true);
    }

private:
    bool holdCompletedImage() {
        if (!bFinish || !previewFromStart || pVCodecContext->frame_num != 1) return false;
        const std::string name = pFormatContext->iformat->name;
        if (name != "image2" && name.find("_pipe") == std::string::npos) return false;
        heldPreviewImage = true;
        frameCount = 1;
        bFinish = false;
        return true;
    }

    int nextFrame(const FrameDataCallBack& callBack, bool synchronize, bool holdSingleImage) {
        if (holdSingleImage && heldPreviewImage) return 0;
        if (videoWorker) {
            const int result = presentQueuedVideo(callBack, synchronize, !synchronize);
            if (holdSingleImage && holdCompletedImage()) return 0;
            return result;
        }
        int response = handleLoop();
        const unsigned char* presented = nullptr;
        int stride = 0, height = 0;
        bool updated = false;
        {
            SpinLockHelper lockHelper(&audioLock);
            if (!bFinish) response = decode_frame([&](const unsigned char* data, int pitch, int rows) {
                presented = data; stride = pitch; height = rows; updated = true;
            }, synchronize);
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
    bool has_audio() const { return !bNoAudio; }
    bool audio_finished() {
        SpinLockHelper lockHelper(&audioLock);
        return bNoAudio || (bAudioFinish && audio_buf_index >= audio_buf_size);
    }
    bool playback_finished() {
        SpinLockHelper lockHelper(&audioLock);
        if (!bFinish || (!bNoAudio && (!bAudioFinish || audio_buf_index < audio_buf_size))) return false;
        // PCM can end between samples of the rounded container duration.
        if (!bNoAudio) return get_audioClock() >= audioOutputClock;
        return totalTimeInMs == INT64_MAX || get_externalClock() * 1000.0 >= totalTimeInMs;
    }
    double get_playbackClock() {
        SpinLockHelper lockHelper(&audioLock);
        return (bNoAudio ? get_externalClock() : get_audioClock()) * 1000.0;
    }

	// ------------------------------------
	// Volume
	// ------------------------------------

	// range: 0 ~ 100
	inline void set_volume(const int volume) {
        SpinLockHelper lockHelper(&audioLock);
		this->volume = static_cast<int>((Range(volume, 0, 100) / 100.0) * 128);
	}

	// range: 0 ~ 100
	inline int get_volume() const {
		return static_cast<int>((volume / 128.0) * 100);
	}

	// range: 0 ~ 128
	inline void set_sdl_volume(const int volume) {
        SpinLockHelper lockHelper(&audioLock);
		this->volume = Range(volume, 0, 128);
	}

	// range: 0 ~ 128
	inline int get_sdl_volume() const {
		return volume;
	}

	// ------------------------------------
	// Audio control
	// ------------------------------------

    inline void set_audioTempo(float value) {
        SpinLockHelper lockHelper(&audioLock);
        update_audioTempo(value);
    }
private:
    inline void update_audioTempo(float atempo, bool rebuild = false) {
#ifndef AUDIO_TEMPO
		this->atempo = ATEMPO_DEFAULT;
#else
		const auto newTempo = atempo > 0
			? (std::min)(atempo, ATEMPO_MAX)
			: ATEMPO_DEFAULT;

		// won't update if param is the same		
		if (!rebuild && NearlyEqualFLT(this->atempo, newTempo)
            && (bNoAudio || filter_graph != nullptr)) {
			return;
		}

        externalPosition = get_externalClock();
        externalTimer = get_curTime();
        this->atempo = newTempo;

		// make sure member value is updated
		if (this->bNoAudio) {

			return;
		}

		std::string fliters;
		auto tempo = this->atempo;

		if (this->atempo > 2.0f) {
			do {
				fliters += "atempo=2.0,";
			} while ((tempo /= 2) > 2.0f);
		}
		else if (this->atempo < 0.5f) {
			do {
				fliters += "atempo=0.5,";
			} while ((tempo *= 2) < 0.5f);
		}

		fliters += std::format("atempo={}", tempo);

		if (strlen(filters_descr) != 0) {
			fliters += std::format(",{}", filters_descr);
		}

        const int result = init_audioFilters(pFormatContext, pACodecContext, filter_graph, fliters.c_str());
        if (result < 0) throw FFMpegException(result);
#endif //  AUDIO_TEMPO
	}

public:
	inline float get_audioTempo() const {
		return this->atempo;
	}

	using Setter = std::function<void* (void* dst, int val, size_t size)>;
	using Mixer = std::function<void(void* dst, const void* src, size_t len, int volume)>;

	inline int audio_fillData(uint8_t* stream, int len, const Setter& setter, const Mixer& mixer) {
        SpinLockHelper lockHelper(&audioLock);

		this->audio_stream = stream;
		this->audio_stream_len = len;
		setter(stream, 0, len);

		bool bValid = !bNoAudio && !bExit && !bPause && !bSeeking && !openingFrame;
		if (!bValid) { return 0; }

		this->audioCallbackStartPts = audioOutputClock;
        // Tempo changes must not retroactively retime samples already submitted.
        this->audioCallbackTempo = atempo;
		this->audioCallbackStartTimer = get_curTime();

		// check the lenth remain in audio cache
		while (len > 0) {
			if (this->bAudioCallbackPause) { break; }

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
                    return static_cast<int>(audio_stream_len) - len;
                }
				else {
					// return the audio data length
                    audio_buf_size = response;
                }

				// reset write index
				audio_buf_index = 0;
			}

            // Preserve a source's delayed audio start as silence on the output
            // timeline instead of jumping the video master clock to the first sample.
            const double step = static_cast<double>(atempo) / (TARGET_SAMPLE_RATE * TARGET_CHANNEL_NUMBER * 2);
            const double bufferedPts = audioPts + audio_buf_index * step;
            if (bufferedPts > audioOutputClock + step * 4) {
                const int silence = static_cast<int>((std::min)(static_cast<double>(len / 4),
                    std::ceil((bufferedPts - audioOutputClock) / (step * 4)))) * 4;
                if (silence) {
                    len -= silence; stream += silence; audioOutputClock += silence * step;
                    continue;
                }
            }
			// calculate the remain length of decode cache, protect if exceeds
			int wt_stream_len = static_cast<int>(audio_buf_size - audio_buf_index);
			if (wt_stream_len > len) { wt_stream_len = len; }

			// mix audio steam from given index
			mixer(stream, audio_buf + audio_buf_index, wt_stream_len, volume);

			// update
			len -= wt_stream_len;
			stream += wt_stream_len;
            audio_buf_index += wt_stream_len;
            audioOutputClock += wt_stream_len * step;
		}

        return static_cast<int>(audio_stream_len) - len;
    }
};
