#pragma once

#include <ranges>

#include "AudioInterface.h"

// Condition_OnVideoFinish
constexpr auto ON_FINISH = 4;
// Condition_OnVideoOpenFailed
constexpr auto ON_OPENFAILED = 5;

using Timer = std::chrono::time_point<std::chrono::steady_clock>;

// Set to 1 for Windows builds that support full-file cache actions.
#ifndef OFE_FFMPEG_LEGACY_CACHE
#define OFE_FFMPEG_LEGACY_CACHE 0
#endif

#if OFE_FFMPEG_LEGACY_CACHE
struct MemVideoLib {
	std::map<std::wstring, Encryption*> data;

	using It = decltype(data.find(std::wstring()));

	MemVideoLib() = default;
	~MemVideoLib() {
		EraseAll();
	}

	inline void PutItem(const std::wstring& key, Encryption* pData) {
		data[key] = pData;
	}

	inline void EraseItem(const std::wstring& key) {
		const auto it = GetItem(key);

		if (it != data.end()) {
			delete it->second;
			data.erase(it);
		}
	}

	inline void EraseAll() {
		for (const auto& pEncryption : data | std::views::values) {
			delete pEncryption;
		}

		data.clear();
	}

	inline It GetItem(const std::wstring& key) {
		return data.find(key);
	}

	inline bool ItemExist(const std::wstring& key) {
		return GetItem(key) != data.end();
	}

	inline bool ItemExist(const It& it) {
		return it != data.end();
	}
};
#endif

struct D3DSharedHandler;
struct D3DLocalHandler;

// The decoder owns both its converted pixel buffer and its D3D shared texture
// descriptor. Neither changes until the owner asks for another frame.
struct OpenedVideo {
    std::unique_ptr<FFMpegPlayback> playback;
    const unsigned char* frame = nullptr;
    int stride = 0, height = 0;
};

struct GlobalData {
    // Do not destroy the last async future on Close or replacement (it joins).
    // Drain before the extension is unloaded.
    std::vector<std::future<OpenedVideo>> retired;
    void reap() {
        std::erase_if(retired, [](const auto& f) {
            return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        });
    }
#if OFE_FFMPEG_LEGACY_CACHE
	std::vector<FFMpeg**> ppFFMpegs_record;
	MemVideoLib* pMemVideoLib = nullptr;
#endif
	AudioInterface* pAI = nullptr;

	GlobalData() {
#if OFE_FFMPEG_LEGACY_CACHE
		pMemVideoLib = new MemVideoLib();
#endif
		pAI = new SMI();
	}

	~GlobalData() {
#if OFE_FFMPEG_LEGACY_CACHE
		delete pMemVideoLib;
#endif
		delete pAI;
	}

	inline void Create(FFMpeg** ppFFMpeg, void* pUserData) {
#if OFE_FFMPEG_LEGACY_CACHE
		// Update global data
		ppFFMpegs_record.emplace_back(ppFFMpeg);
#endif

		pAI->AddInstance(ppFFMpeg, pUserData);
	}

	inline void Destroy(FFMpeg** ppFFMpeg) {
#if OFE_FFMPEG_LEGACY_CACHE
		const auto recordIt = std::ranges::find(ppFFMpegs_record, ppFFMpeg);
		if (recordIt != ppFFMpegs_record.end()) {
			ppFFMpegs_record.erase(recordIt);
		}
#endif

		pAI->RemoveInstance(ppFFMpeg, nullptr);	
	}
};
