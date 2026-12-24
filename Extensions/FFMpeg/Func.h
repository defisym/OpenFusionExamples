// ReSharper disable CppInconsistentNaming
// ReSharper disable CppTooWideScope
#pragma once

#include <functional>
#include <limits>
#include <string_view>
#include "FFMpegAVIO.h"
#include "Encryption/Core.h"
#include "../_DeLib/EventFiles.h"
#include "Encryption/KeyGen.h"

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

inline void HandleOpenFailure(LPRDATA rdPtr, std::wstring& filePath, std::wstring& key,
    const FFMpegOptions& opt, size_t ms);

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
    if (!rdPtr->bOpen) rdPtr->pFilePath->clear();
}

inline void OpenGeneral(LPRDATA rdPtr, std::wstring& filePath, std::wstring& key,
	const FFMpegOptions& opt = FFMpegOptions(), const size_t ms = 0) {
	CloseGeneral(rdPtr);

	try {
		do {
			// URL:
			//	http://...	https://...
			//	ftp://...	file://...
			const auto bUrl = [&] {
				const auto idx = filePath.find_first_of(L':');
				if (idx == std::wstring::npos) { return false; }
				if (filePath[idx + 1] != L'/' || filePath[idx + 2] != L'/') { return false; }

				const auto prefix = filePath.substr(0, idx);
				return StrIEqu(prefix.c_str(), L"http")
					|| StrIEqu(prefix.c_str(), L"https")
					|| StrIEqu(prefix.c_str(), L"ftp")
					|| StrIEqu(prefix.c_str(), L"file");
				}();

			if (bUrl) {
				rdPtr->playback = new FFMpegPlayback(ofe::files::localPath(filePath), opt);
				break;
			}

			const auto address = ParseVideoMemoryValue(filePath, true);
			const auto sz = ParseVideoMemoryValue(key, false);

			if (address && sz) {
				auto pData = reinterpret_cast<uint8_t*>(address);
				rdPtr->playback = new FFMpegPlayback(pData, sz, opt);
				break;
			}

			// Unencrypted file
			if (StrEmpty(key.c_str())) {
				rdPtr->playback = new FFMpegPlayback(ofe::files::localPath(filePath), opt);
				break;
			}

#if OFE_FFMPEG_LEGACY_CACHE
			if (rdPtr->bCache) {
				rdPtr->pEncrypt = LoadMemVideo(rdPtr, filePath, key);
				if (!rdPtr->pEncrypt) throw FFMpegException::InputFailure();

				rdPtr->playback = new FFMpegPlayback(rdPtr->pEncrypt->GetOutputData(), rdPtr->pEncrypt->GetOutputDataLength(), opt);
				break;
			}
#endif

			// Stream encrypted files unless the legacy cache handled this open.
			auto inputOptions = opt;

			try {
				auto source = ofe::files::openRead(std::filesystem::path(filePath));
				const auto material = encryption::keygen::from_wide(key,
					encryption::keygen::native_seed_width);

				inputOptions.createInput = ofe::avio::makeInput<encryption::DecryptReader>(source, material);
			} catch (...) {
				throw FFMpegException::InputFailure();
			}

			rdPtr->playback = new FFMpegPlayback(filePath, inputOptions);
		} while (false);
        rdPtr->pFFMpeg = &rdPtr->playback->decoder();

		// update state
		rdPtr->bOpen = true;
		*rdPtr->pFilePath = filePath;
		rdPtr->bPlay = rdPtr->bPlayAfterLoad;
		rdPtr->bPlayStateUpdated = true;

        // update copy adapter
        UpdateCopyAdapter(rdPtr->pCopyAdapter, rdPtr, rdPtr->pFFMpeg->get_copyToTextureState()
            ? rdPtr->pFFMpeg->get_hwDeviceType() : AV_HWDEVICE_TYPE_NONE);

		// update display
        UpdateScale(rdPtr, rdPtr->pFFMpeg->get_width(), rdPtr->pFFMpeg->get_height());
        rdPtr->pCopyAdapter->InitTexture(rdPtr->pDisplaySf,
            rdPtr->pFFMpeg->get_width(), rdPtr->pFFMpeg->get_height());
		
        if (rdPtr->playback->open(static_cast<int>(ms), rdPtr->bAccurateSeek,
            OpeningFrameCallback(rdPtr)) < 0)
            throw FFMpegException(FFMpegException_DecodeFailed);

		// update FFMpeg
		// audio pause is updated in handle routine, in case event cost a long time
		// rdPtr->pFFMpeg->set_pause(!rdPtr->bPlay, false);

		rdPtr->pFFMpeg->set_loop(rdPtr->bLoop);
		rdPtr->pFFMpeg->set_volume(rdPtr->volume);

		rdPtr->pFFMpeg->set_audioTempo(rdPtr->atempo);
		rdPtr->atempo = rdPtr->pFFMpeg->get_audioTempo();

		ReDisplay(rdPtr);
	}
    catch (const FFMpegException& error) {
        if (error.inputFailed) {
            CloseGeneral(rdPtr);
            ReportOpenFailure(rdPtr, filePath);
            return;
        }

        HandleOpenFailure(rdPtr, filePath, key, opt, ms);
    }
}

inline void HandleOpenFailure(LPRDATA rdPtr, std::wstring& filePath, std::wstring& key,
    const FFMpegOptions& opt, size_t ms) {
    CloseGeneral(rdPtr);

    auto retry = opt;
    if (retry.TryNextDecoder()) {
        OpenGeneral(rdPtr, filePath, key, retry, ms);
        return;
    }

    ReportOpenFailure(rdPtr, filePath);
}

// A successful open has already delivered the first picture.
inline LPSURFACE CurrentVideoSurface(LPRDATA rdPtr) {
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
