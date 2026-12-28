// ReSharper disable CppInconsistentNaming
// ReSharper disable CppTooWideScope
#pragma once

#include <limits>
#include <functional>
#include <string_view>

#include "EventFiles.h"
#include "Encryption/Core.h"
#include "Encryption/KeyGen.h"

#include "FFMpegAVIO.h"
#include "FFMpegAdapter.h"
#include "CopyAdapter.h"

#if OFE_FFMPEG_LEGACY_CACHE
// -----------------------------
// Forward declaration
// -----------------------------

inline void CleanCache(LPRDATA rdPtr, bool forceClean = false);
#endif

// -----------------------------
// Display
// -----------------------------

inline void UpdateScale(LPRDATA rdPtr, int width, int height) {
	if (rdPtr->bStretch) {
		rdPtr->rc.rcScaleX = static_cast<float>(static_cast<double>(rdPtr->swidth) / width);
		rdPtr->rc.rcScaleY = static_cast<float>(static_cast<double>(rdPtr->sheight) / height);
	}
	else {
		rdPtr->rc.rcScaleX = 1.0;
		rdPtr->rc.rcScaleY = 1.0;
	}
}

inline void ReDisplay(LPRDATA rdPtr) {
    if (!rdPtr->pFFMpeg) return;
	if (rdPtr->pDisplaySf != nullptr && rdPtr->pDisplaySf->IsValid()) {
		//callRunTimeFunction(rdPtr, RFUNCTION_REDRAW, 0, 0);
		rdPtr->bChanged = true;
		rdPtr->rc.rcChanged = true;

		// use video resolution to fix collision, as scale works differently here
		UpdateHoImgInfo(rdPtr
			//, rdPtr->swidth, rdPtr->sheight
			, rdPtr->pFFMpeg->get_width(), rdPtr->pFFMpeg->get_height()
			, (float)rdPtr->rc.rcScaleX, (float)rdPtr->rc.rcScaleY
			, HotSpotPos::LT, 0, 0
			, 0);
	}
}

inline bool BlitVideoFrame(LPRDATA rdPtr, size_t ms, const LPSURFACE& pSf) {
    if (!rdPtr->pFFMpeg) return false;
    bool copied = false;
    const int result = rdPtr->pFFMpeg->get_videoFrame(ms, rdPtr->bAccurateSeek,
        [&] (const unsigned char* pData, const int stride, const int height) {
            if (rdPtr->pFFMpeg->get_copyToTextureState()) { rdPtr->pFFMpeg->gpu_wait(); }

            copied = rdPtr->pCopyAdapter->CopyTexture(pSf, pData, stride, height);
            if (copied) ReDisplay(rdPtr);
        });
    return result >= 0 && copied;
}

inline bool PresentVideoFrame(LPRDATA rdPtr, const unsigned char* data, int stride, int height) {
    if (!rdPtr->pCopyAdapter->CopyTexture(rdPtr->pDisplaySf, data, stride, height)) return false;
    ReDisplay(rdPtr);
    return true;
}

inline void NextVideoFrame(LPRDATA rdPtr) {
    if (rdPtr->pFFMpeg == nullptr) { return; }

	rdPtr->playback->get_nextFrame([&](const unsigned char* pData, const int stride, const int height) {
        PresentVideoFrame(rdPtr, pData, stride, height);
		});
}

// convert pSrc to pDst if needed
inline long ReturnVideoFrame(LPRDATA rdPtr, bool bWantHWA, const LPSURFACE& pSrc, LPSURFACE& pDst) {
    // want bitmap
	if (!bWantHWA) {
        // source is bitmap
        if(!IsHWA(pSrc)){ return ConvertToLong(pSrc); }
        // source is HWA
        else {
            delete pDst;
            pDst = nullptr;
            pDst = ConvertBitmap(rdPtr, pSrc);

            return ConvertToLong(pSrc);
        }
	}
    // want HWA
	else {
        // source is HWA
        if (IsHWA(pSrc)) { return ConvertToLong(pSrc); }
        // source is bitmap
        else {
            delete pDst;
            pDst = nullptr;
            pDst = ConvertHWATexture(rdPtr, pSrc);

            return ConvertToLong(pDst);
        }
	}
}

// -----------------------------
// Video control
// -----------------------------

inline bool VideoSingleFrame(LPRDATA rdPtr) {
    return rdPtr->pFFMpeg->isSingleFrame();
}

inline FrameDataCallBack OpeningFrameCallback(LPRDATA rdPtr) {
    return [rdPtr](const unsigned char* pData, int stride, int height) {
        if (rdPtr->pFFMpeg->get_copyToTextureState()) rdPtr->pFFMpeg->gpu_wait();
        if (!PresentVideoFrame(rdPtr, pData, stride, height))
            throw FFMpegException(FFMpegException_DecodeFailed);
    };
}

// seek video to given position, return false on decode error
// by default, it will decode to first valid frame (accurate seek enabled & not `AVSEEK_FLAG_BYTE`)
// and revert back if target timestamp is 0
// this behaviour can be controlled by flags
inline bool SetPositionGeneral(LPRDATA rdPtr, int ms, int flags = SeekFlags) {
    if (!rdPtr->bOpen) { return true; }

    try {
        return rdPtr->playback->seek(ms, flags, rdPtr->bAccurateSeek,
            OpeningFrameCallback(rdPtr)) >= 0;
    } catch (const FFMpegException&) {
        return false;
    }
}

inline bool GetVideoPlayState(LPRDATA rdPtr) {
	if (rdPtr->pFFMpeg == nullptr) {
		return false;
	}

	return rdPtr->bPlay
		? rdPtr->bLoop
			? true
			: !rdPtr->pFFMpeg->get_finishState()
		: false;
}

inline bool GetVideoFinishState(LPRDATA rdPtr) {
	if (rdPtr->pFFMpeg == nullptr) {
		return false;
	}

	return rdPtr->pFFMpeg != nullptr && rdPtr->pFFMpeg->get_finishState();
}

#if OFE_FFMPEG_LEGACY_CACHE
inline Encryption* LoadMemVideo(LPRDATA rdPtr, const std::wstring& filePath, const std::wstring& key) {
    auto cache = rdPtr->pData->pMemVideoLib;
    const auto it = cache->GetItem(filePath);
    if (cache->ItemExist(it)) return it->second;

    try {
        auto video = std::make_unique<Encryption>();
        video->GenerateKey(key.c_str());

        try {
            if (!video->DecryptFileDirectly(filePath.c_str())) return nullptr;
        } catch (const std::bad_alloc&) {
            CleanCache(rdPtr, true);
            if (!video->DecryptFileDirectly(filePath.c_str())) return nullptr;
        }

        if (!video->GetOutputDataLength()) return nullptr;

        cache->PutItem(filePath, video.get());
        return video.release();
    } catch (const std::exception&) {
        return nullptr;
    }
}
#endif

inline void CloseGeneral(LPRDATA rdPtr) {
    if (rdPtr->opening->valid()) {
        (*rdPtr->cancelOpen)->store(true);
        if (rdPtr->borrowedOpen) {
            // The caller may free a raw memory source immediately after Close.
            rdPtr->opening->wait();
            *rdPtr->opening = {};
        } else {
            rdPtr->pData->retired.emplace_back(std::move(*rdPtr->opening));
        }
    }
    rdPtr->borrowedOpen = false;
    rdPtr->cancelOpen->reset();
	delete rdPtr->playback;
	rdPtr->playback = nullptr;
	rdPtr->pFFMpeg = nullptr;

#if OFE_FFMPEG_LEGACY_CACHE
	// Only cached videos use this pointer. The cache owns the decrypted data.
	rdPtr->pEncrypt = nullptr;
#endif

	rdPtr->bOpen = false;
	rdPtr->bPlay = false;

	*rdPtr->pFilePath = L"";
}

// Fusion only requests hardware decoding when it can display the texture directly.
inline void UpdateHardwareDecode(LPRDATA rdPtr) {
    const auto type = rdPtr->hwDeviceType;
    if (rdPtr->bCopyToTexture && type == AV_HWDEVICE_TYPE_D3D11VA
        && FFMpegAdapterSupport(type) && CopyAdapterSupport(rdPtr, type)) return;

    rdPtr->bCopyToTexture = false;
    rdPtr->hwDeviceType = AV_HWDEVICE_TYPE_NONE;
}

inline FFMpegOptions GetOptions(LPRDATA rdPtr) {
	FFMpegOptions opt;

    opt.flag = rdPtr->hwDeviceType;
    // ForceNoAudio if audio interface init failed
    if (!rdPtr->pData->pAI->IsInitialized()) { opt.flag |= FFMpegFlag_ForceNoAudio; }
    if (rdPtr->bForceNoAudio) { opt.flag |= FFMpegFlag_ForceNoAudio; }
    if (rdPtr->bCopyToTexture) {
        opt.flag |= FFMpegFlag_CopyToTexture;
        if (rdPtr->bSharedHardWareDevice) { opt.flag |= FFMpegFlag_SharedHardWareDevice; }
    }

	opt.videoCodecName = *rdPtr->pVideoOverrideCodecName;
	opt.audioCodecName = *rdPtr->pAudioOverrideCodecName;
    
    opt.SetThreadCount(rdPtr->threadCount);

	return opt;
}

// Fusion can pass a pointer as a signed decimal integer. Only complete
// decimal arguments designate memory, never a numeric prefix of a path/key.
inline size_t ParseVideoMemoryValue(std::wstring_view text, bool address) {
    if (text.empty()) return 0;

    const auto negative = text.front() == L'-';
    if (negative && !address) return 0;
    if (negative || text.front() == L'+') text.remove_prefix(1);

    constexpr auto maxValue = (std::numeric_limits<size_t>::max)();
    const auto limit = negative ? maxValue / 2 + 1 : maxValue;
    auto value = size_t{0};

    for (const auto ch : text) {
        if (ch < L'0' || ch > L'9') return 0;

        const auto digit = static_cast<size_t>(ch - L'0');
        if (value > (limit - digit) / 10) return 0;

        value = value * 10 + digit;
    }

    return negative ? size_t{0} - value : value;
}

inline void ReportOpenFailure(LPRDATA rdPtr, const std::wstring& filePath) {
    *rdPtr->pFilePath = filePath;
    CallEvent(ON_OPENFAILED);

    // The event may have synchronously opened a replacement video.
    if (!rdPtr->bOpen && !rdPtr->opening->valid()) rdPtr->pFilePath->clear();
}

inline void OpenGeneral(LPRDATA rdPtr, const std::wstring& filePath, const std::wstring& key,
    FFMpegOptions opt = {}, const size_t ms = 0) {
    CloseGeneral(rdPtr);
    *rdPtr->pFilePath = filePath;
    rdPtr->bPlay = rdPtr->bPlayAfterLoad;
    rdPtr->bResetDisplay = false;
    try {
        const auto address = ParseVideoMemoryValue(filePath, true);
        size_t length = ParseVideoMemoryValue(key, false);
        auto* data = reinterpret_cast<uint8_t*>(address);
        rdPtr->borrowedOpen = data && length;
        const bool url = filePath.find(L"://") != std::wstring::npos;
#if OFE_FFMPEG_LEGACY_CACHE
        if (!url && !(data && length) && rdPtr->bCache && !key.empty()) {
            auto* cached = LoadMemVideo(rdPtr, filePath, key);
            if (!cached) throw FFMpegException::InputFailure();
            data = cached->GetOutputData();
            length = cached->GetOutputDataLength();
        }
#endif
        // Keep the existing zero-copy contract for caller-owned memory.
        // Legacy cache entries can be erased independently, so pin a snapshot.
#if OFE_FFMPEG_LEGACY_CACHE
        if (data && length && !rdPtr->borrowedOpen) {
            auto bytes = std::make_shared<std::vector<uint8_t>>(data, data + length);
            auto source = std::make_shared<ofe::files::MemorySource>(bytes->data(), length, bytes);
            opt.createInput = ofe::avio::makeInput<ofe::files::Reader>(source);
            data = nullptr;
        }
#endif
        opt.cancelOpen = *rdPtr->cancelOpen = std::make_shared<std::atomic_bool>(false);
        const bool accurate = rdPtr->bAccurateSeek;
        *rdPtr->opening = std::async(std::launch::async, [filePath, key, opt, ms, accurate, url, data, length]() mutable {
            if (!(data && length) && !opt.createInput && !url && !key.empty()) {
                auto source = ofe::files::openRead(std::filesystem::path(filePath));
                const auto material = encryption::keygen::from_wide(key, encryption::keygen::native_seed_width);
                opt.createInput = ofe::avio::makeInput<encryption::DecryptReader>(source, material);
            }
            for (;;) {
                if (opt.cancelOpen->load()) throw FFMpegException::InputFailure(AVERROR_EXIT);
                try {
                    OpenedVideo video;
                    video.playback = data && length
                        ? std::make_unique<FFMpegPlayback>(data, length, opt)
                        : std::make_unique<FFMpegPlayback>(filePath, opt);
                    const int status = video.playback->open(static_cast<int>(ms), accurate,
                        [&](const unsigned char* pixels, int pitch, int rows) {
                            video.frame = pixels;
                            video.stride = pitch;
                            video.height = rows;
                        });
                    if (status < 0 || !video.frame) throw FFMpegException(FFMpegException_DecodeFailed, status);
                    return video;
                } catch (const FFMpegException& ex) {
                    if (ex.inputFailed || !opt.TryNextDecoder()) throw;
                }
            }
        });
    } catch (...) {
        CloseGeneral(rdPtr);
        ReportOpenFailure(rdPtr, filePath);
    }
}

// Poll from the regular frame loop. Explicit consumers synchronize once,
// then all subsequent queries use the same published surface.
inline void FinishOpening(LPRDATA rdPtr, bool wait = true) {
    auto& future = *rdPtr->opening;
    if (!future.valid() || (!wait && future.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) return;
    try {
        auto video = future.get();
        rdPtr->playback = video.playback.release();
        auto& decoder = rdPtr->playback->decoder();
        UpdateCopyAdapter(rdPtr->pCopyAdapter, rdPtr, decoder.get_copyToTextureState()
            ? decoder.get_hwDeviceType() : AV_HWDEVICE_TYPE_NONE);
        UpdateScale(rdPtr, decoder.get_width(), decoder.get_height());
        rdPtr->pCopyAdapter->InitTexture(rdPtr->pDisplaySf, decoder.get_width(), decoder.get_height());
        decoder.set_loop(rdPtr->bLoop);
        decoder.set_volume(rdPtr->volume);
        decoder.set_audioTempo(rdPtr->atempo);
        rdPtr->atempo = decoder.get_audioTempo();
        rdPtr->pFFMpeg = &decoder;
        OpeningFrameCallback(rdPtr)(video.frame, video.stride, video.height);
        rdPtr->bOpen = true;
        rdPtr->bPlayStateUpdated = true;
        ReDisplay(rdPtr);
    } catch (...) {
        const auto path = *rdPtr->pFilePath;
        CloseGeneral(rdPtr);
        ReportOpenFailure(rdPtr, path);
    }
}

inline LPSURFACE CurrentVideoSurface(LPRDATA rdPtr) {
    FinishOpening(rdPtr);
    return rdPtr->bOpen ? rdPtr->pDisplaySf : nullptr;
}

#if OFE_FFMPEG_LEGACY_CACHE
// -----------------------------
// Cache control
// -----------------------------

inline auto GetRefList(LPRDATA rdPtr) {
	std::vector<const uint8_t*> pBufs;

	if(rdPtr->pData->pMemVideoLib->data.empty()) {
		return pBufs;
	}

	pBufs.reserve(rdPtr->pData->pMemVideoLib->data.size());

	for (const auto& ppFFMpeg : rdPtr->pData->ppFFMpegs_record) {
		const auto pFFMpeg = *ppFFMpeg;

		if (!pFFMpeg) {
			continue;
		}

		auto pBufSrc = pFFMpeg->get_memBufSrc();

		pBufs.emplace_back(pBufSrc);
	}

	return pBufs;
}

inline auto GetToRemove(LPRDATA rdPtr, const std::vector<const uint8_t*>& pBufs) {
	std::vector<const std::wstring*> toRemove;

	if (rdPtr->pData->pMemVideoLib->data.empty()) {
		return toRemove;
	}

	toRemove.reserve(rdPtr->pData->pMemVideoLib->data.size());

	for (auto& [name, pEncrypt] : rdPtr->pData->pMemVideoLib->data) {
		auto it = std::ranges::find(pBufs, pEncrypt->GetOutputData());

		// not referred
		if (it == pBufs.end()) {
			toRemove.emplace_back(&name);
		}
	}

	return toRemove;
}

inline void CleanCache(LPRDATA rdPtr, bool forceClean) {
	auto ExceedMemLimit = [] (size_t memLimit = DEFAULT_MEMORYLIMIT) {
		return memLimit <= GetProcessMemoryUsageMB();
	};

	if (!rdPtr->bCache) {
		return;
	}

	if (rdPtr->pData->pMemVideoLib->data.empty()) {
		return;
	}

	forceClean |= SystemMemoryNotEnough();

	if (!forceClean && !ExceedMemLimit()) {
		return;
	}

	const auto pBufs = GetRefList(rdPtr);
	const auto toRemove = GetToRemove(rdPtr, pBufs);

	const auto curLimit = GetProcessMemoryUsageMB();
	const auto limit = min(curLimit, DEFAULT_MEMORYLIMIT) / 4;

	for (auto& pStr : toRemove) {
		if (!ExceedMemLimit(limit)) {
			break;
		}

		rdPtr->pData->pMemVideoLib->EraseItem(*pStr);
	}

	return;
}
#endif
