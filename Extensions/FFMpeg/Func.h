// ReSharper disable CppInconsistentNaming
// ReSharper disable CppTooWideScope
#pragma once

#include <functional>

#include "FFMpegAdapter.h"
#include "CopyAdapter.h"

// -----------------------------
// Forward declaration
// -----------------------------

inline void CleanCache(LPRDATA rdPtr, bool forceClean = false);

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
	if (rdPtr->pDisplaySf != nullptr && rdPtr->pDisplaySf->IsValid()) {
		//callRunTimeFunction(rdPtr, RFUNCTION_REDRAW, 0, 0);
		rdPtr->bChanged = true;
		rdPtr->rc.rcChanged = true;

		// use video resolution to fix collision, as scale works differently here
		UpdateHoImgInfo(rdPtr
			//, rdPtr->swidth, rdPtr->sheight
			, rdPtr->pDisplaySf->GetWidth(), rdPtr->pDisplaySf->GetHeight()
			, (float)rdPtr->rc.rcScaleX, (float)rdPtr->rc.rcScaleY
			, HotSpotPos::LT, 0, 0
			, 0);
	}
}

inline void BlitVideoFrame(LPRDATA rdPtr, size_t ms, const LPSURFACE& pSf) {
	if (rdPtr->pFFMpeg == nullptr) {
		return;
	}

    rdPtr->pFFMpeg->get_videoFrame(ms, rdPtr->bAccurateSeek,
        [&] (const unsigned char* pData, const int stride, const int height) {
            if (rdPtr->pFFMpeg->get_copyToTextureState()) { rdPtr->pFFMpeg->gpu_wait(); }

            rdPtr->pCopyAdapter->CopyTexture(pSf, pData, stride, height);
            ReDisplay(rdPtr);
        });
}

inline void PresentVideoFrame(LPRDATA rdPtr, const unsigned char* data, int stride, int height) {
    if (!rdPtr->pFFMpeg->get_copyToTextureState() && PIXEL_BYTE == 4) {
        const int width = stride / PIXEL_BYTE;
        if (rdPtr->pCopyAdapter->InitTexture(rdPtr->pDisplaySf, width, height))
            UpdateScale(rdPtr, width, height);
    }
    if (rdPtr->pCopyAdapter->CopyTexture(rdPtr->pDisplaySf, data, stride, height))
        ReDisplay(rdPtr);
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
    return rdPtr->pFFMpeg->get_videoFrameCount() == 1;
}

inline FrameDataCallBack OpeningFrameCallback(LPRDATA rdPtr) {
    return [rdPtr](const unsigned char* pData, int stride, int height) {
        if (rdPtr->pFFMpeg->get_copyToTextureState()) rdPtr->pFFMpeg->gpu_wait();
        PresentVideoFrame(rdPtr, pData, stride, height);
    };
}

// seek video to given position, return false on decode error
// by default, it will decode to first valid frame (accurate seek enabled & not `AVSEEK_FLAG_BYTE`)
// and revert back if target timestamp is 0
// this behaviour can be controlled by flags
inline bool SetPositionGeneral(LPRDATA rdPtr, int ms, int flags = SeekFlags) {
    if (!rdPtr->bOpen) { return true; }

    return rdPtr->playback->seek(ms, flags, rdPtr->bAccurateSeek,
        OpeningFrameCallback(rdPtr)) >= 0;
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

inline Encryption* LoadMemVideo(LPRDATA rdPtr, const std::wstring& filePath, const std::wstring& key) {
	const auto pMemVideoLib = rdPtr->pData->pMemVideoLib;

	if (rdPtr->bCache) {
		auto it = pMemVideoLib->GetItem(filePath);

		if (pMemVideoLib->ItemExist(it)) {
			return it->second;
		}
	}

	const auto pEncrypt = new Encryption;
	pEncrypt->GenerateKey(key.c_str());

	try {		
		pEncrypt->DecryptFileDirectly(filePath.c_str());
	}
	catch ([[maybe_unused]] std::bad_alloc& e) {
		if (rdPtr->bCache) {
			CleanCache(rdPtr, true);
			pEncrypt->DecryptFileDirectly(filePath.c_str());			
		}
	}
	
	if (rdPtr->bCache) {
		pMemVideoLib->PutItem(filePath, pEncrypt);
	}

	return pEncrypt;
}

inline void CloseGeneral(LPRDATA rdPtr) {
	delete rdPtr->playback;
	rdPtr->playback = nullptr;
	rdPtr->pFFMpeg = nullptr;

	if (!rdPtr->bCache) {
		delete rdPtr->pEncrypt;
	}

	rdPtr->pEncrypt = nullptr;

	rdPtr->bOpen = false;
	rdPtr->bPlay = false;

	*rdPtr->pFilePath = L"";
}

// each time update AVHWDeviceType 
// should call this function to verify support
inline bool CopyToTextureValid(LPRDATA rdPtr, const AVHWDeviceType type) {
    return FFMpegAdapterSupport(type) && CopyAdapterSupport(rdPtr, type);
}

inline FFMpegOptions GetOptions(LPRDATA rdPtr) {
	FFMpegOptions opt;

    opt.flag = rdPtr->hwDeviceType;
    // ForceNoAudio if audio interface init failed
    if (!rdPtr->pData->pAI->IsInitialized()) { opt.flag |= FFMpegFlag_ForceNoAudio; }
    if (rdPtr->bForceNoAudio) { opt.flag |= FFMpegFlag_ForceNoAudio; }
    // bCopyToTexture is updated by CopyToTextureValid each time updated
    // won't be true if FFMpegAdapter and CopyAdapter not supported
    if (rdPtr->bCopyToTexture) { opt.flag |= FFMpegFlag_CopyToTexture; }
    if (rdPtr->bSharedHardWareDevice) { opt.flag |= FFMpegFlag_SharedHardWareDevice; }

	opt.videoCodecName = *rdPtr->pVideoOverrideCodecName;
	opt.audioCodecName = *rdPtr->pAudioOverrideCodecName;
    
    opt.SetThreadCount(rdPtr->threadCount);

	return opt;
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
				rdPtr->playback = new FFMpegPlayback(filePath, opt);
				break;
			}

			// Pointer address
			//	validation of address is not granteed
			const auto pData = reinterpret_cast<uint8_t*>(ston<size_t>(filePath.c_str()));  // NOLINT(performance-no-int-to-ptr)
			const auto sz = ston<size_t>(key.c_str());
			const auto bFromMem = pData != nullptr && sz != 0;

			if(bFromMem) {
				rdPtr->playback = new FFMpegPlayback(pData, sz, opt);
				break;
			}

			// Unencrpyted file
			if (StrEmpty(key.c_str())) {
				rdPtr->playback = new FFMpegPlayback(filePath, opt);
				break;
			}

			// Encrypted file
			rdPtr->pEncrypt = LoadMemVideo(rdPtr, filePath, key);
			rdPtr->playback = new FFMpegPlayback(rdPtr->pEncrypt->GetOutputData(), rdPtr->pEncrypt->GetOutputDataLength(), opt);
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
		
        // display first valid frame
        if (rdPtr->playback->startVideoPlayback(static_cast<int>(ms), rdPtr->bAccurateSeek) < 0)
            throw FFMpegException(FFMpegException_DecodeFailed);
        if (rdPtr->bWaitForFirstFrame) {
            if (rdPtr->playback->waitForFirstFrame(OpeningFrameCallback(rdPtr)) < 0)
                throw FFMpegException(FFMpegException_DecodeFailed);
        }

		// update FFMpeg
		// audio pause is updated in handle routine, in case event cost a long time
		// rdPtr->pFFMpeg->set_pause(!rdPtr->bPlay, false);

		rdPtr->pFFMpeg->set_loop(rdPtr->bLoop);
		rdPtr->pFFMpeg->set_volume(rdPtr->volume);

		rdPtr->pFFMpeg->set_audioTempo(rdPtr->atempo);
		rdPtr->atempo = rdPtr->pFFMpeg->get_audioTempo();

		ReDisplay(rdPtr);
	}
	catch ([[maybe_unused]] FFMpegException& e) {
		CloseGeneral(rdPtr);

        // fallback to software decode
        if (rdPtr->hwDeviceType != AV_HWDEVICE_TYPE_NONE || rdPtr->bCopyToTexture) {
            rdPtr->hwDeviceType = AV_HWDEVICE_TYPE_NONE;
            rdPtr->bCopyToTexture = false;

            OpenGeneral(rdPtr, filePath, key, GetOptions(rdPtr), ms);
        }
        // fallback to default decoder
        else if (!opt.NoOverride()) {
            FFMpegOptions newOpt = opt;
            newOpt.ResetOverride();

            OpenGeneral(rdPtr, filePath, key, newOpt, ms);
        }
        else {
            // update path for condition to check
            *rdPtr->pFilePath = filePath;

            CallEvent(ON_OPENFAILED);

            *rdPtr->pFilePath = L"";
        }
	}
}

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

	toRemove.reserve((std::max)(0u, rdPtr->pData->pMemVideoLib->data.size() - pBufs.size()));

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
