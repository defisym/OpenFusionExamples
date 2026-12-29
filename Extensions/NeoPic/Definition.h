#pragma once

#include <mutex>
#include <condition_variable>

#include <thread>
#include <algorithm>
#include <ranges>

#include "NeoPicCache.h"
#include "EffectEx.h"
#include "Encryption.h"
#include "WindowsCommon.h"

struct tagRDATA;
typedef tagRDATA RUNDATA;
typedef RUNDATA* LPRDATA;

constexpr auto ONPRELOADCOMPLETE = 0;
constexpr auto ONITREFCOUNT = 1;
constexpr auto ONANIMATIONFINISHED = 5;
constexpr auto ONLOADCALLBACK = 8;

struct ZoomScale {
	float XScale;
	float YScale;

	inline bool operator ==(const ZoomScale& B) const {
		return (this->XScale == B.XScale) && (this->YScale == B.YScale);
	}
};

struct LoadCallbackInfo {
	std::wstring callbackFileName;
	NeoPicTextureHandle texture;
};

struct ShaderRef {
	bool operator()(const NeoPicTexture& texture) const;
	LPRO pObject = nullptr;

	CEffectEx* pEffect = nullptr;
	LPCSTR m_pFxBuf = nullptr;

	std::wstring paramName;

	ShaderRef(LPRO pObject, CEffectEx* pEffect, const std::wstring& paramName) {
		this->pObject = pObject;
		this->pEffect = pEffect;
		this->paramName = paramName;

		this->m_pFxBuf = pEffect->m_pFxBuf;
	}
};

using List = std::vector<std::wstring>;
using KeepList = List;
using pPreLoadList = List*;
using PreLoadList = List;

using FileList = List;
using FileListMap = std::map<std::wstring, FileList>;

template<typename T>
constexpr auto MemRange(T X) { return ::Range(X, (T)0, (T)MAX_MEMORYLIMIT); }

constexpr auto DEFAULT_FILELISTSIZE = 1000;
constexpr auto Delimiter = L'|';

// Each name has its own cache policy, directory index and preload worker.
// The process handle and rendering capabilities belong to the application.
struct NeoPicFusionLibrary : NeoPicLibrary {
	const HANDLE process;
	const bool autoClean;
	const size_t memoryLimit;
	const size_t sizeLimit;
	FileListMap fileLists;
	std::vector<LPRDATA> objects;

	NeoPicFusionLibrary(HANDLE process, bool clean, size_t memory, size_t size)
		: process(process), autoClean(clean), memoryLimit(memory), sizeLimit(size) {}

	void RegisterInstance(LPRDATA object) {
		objects.push_back(object);
		if (objects.size() == 1) preload.ResumePreload(object);
	}

	void UnregisterInstance(LPRDATA object) {
		std::erase(objects, object);
		preload.ReplaceObject(object, ActiveObject());
	}

	LPRDATA ActiveObject(LPRDATA preferred = nullptr) const {
		if (objects.empty()) return nullptr;
		if (preferred && std::ranges::find(objects, preferred) != objects.end()) return preferred;
		return objects.front();
	}

	void AppendKeepList(const FileList& names, const std::wstring& basePath) {
		FileList paths;
		GetFullPathByFileName(paths, names, basePath);
		gc.AppendKeepList(paths);
	}

	inline bool NeedUpdateLib(const LPCWSTR Item) const {
		const auto fullPath = GetFullPathNameStr(Item);
		const auto it = entries.find(fullPath);

		if (it != entries.end()
			&& it->second.Hash != GetFileHash(fullPath)) {
			return true;
		}

		return false;
	}

	inline void EraseLib(const LPCWSTR item) {
		EraseUnused(GetFullPathNameStr(item));
	}

	inline static SIZE_T GetMemoryUsageMB(SurfaceMemUsage usage, HANDLE hProcess) {
		const auto [estimateRAMSizeMB, estimateVRAMSizeMB] = usage;

		return (std::max)(GetProcessMemoryUsageMB(hProcess)
			, static_cast<SIZE_T>((std::max)(estimateRAMSizeMB, estimateVRAMSizeMB)));
	}

	inline SIZE_T GetMemoryUsageMB() const {
		return GetMemoryUsageMB(GetEstimateMemUsage(), process);
	}

	inline static auto GetMemLimit(size_t memLimit) {
		return (std::min)(memLimit - CLEAR_MEMRANGE, static_cast<size_t>(MAX_MEMORYLIMIT));
	}

	inline bool ExceedMemLimit(size_t memLimit) const {	
		return GetMemLimit(memLimit) <= GetMemoryUsageMB();
	}

	inline FileList* GetFileList(const std::wstring& basePath) {
		const auto fullPath = GetFullPathNameStr(basePath);
		const auto searchPath = fullPath.ends_with(L'\\') ? fullPath.substr(0, fullPath.size() - 1) : fullPath;
		auto [it, inserted] = fileLists.try_emplace(searchPath);
		if (inserted) {
			it->second.reserve(DEFAULT_FILELISTSIZE);
			::GetFileList(&it->second, searchPath);
		}
		return &it->second;
	}

	// search files in base path, if contains, update in list to full path
	inline void GetFullPathByFileName(FileList& outList, const FileList& inList, const std::wstring& basePath) {
		outList.reserve(inList.size());

		const auto pFileList = GetFileList(basePath);

		for (auto& it : inList) {
			// fix first element miss
			bool initFinish = false;

			for (auto fileIt = pFileList->begin(); fileIt != pFileList->end();) {
				fileIt = std::find_if(fileIt + initFinish, pFileList->end(), [&] (const std::wstring& file) {
					const auto pos = file.find_last_of(L'\\') + 1;
					const std::wstring_view fileName(file.c_str() + pos, file.size() - pos);

					if (fileName == it) {
						return true;
					}

					return false;
					});

				if (fileIt != pFileList->end()) {
					outList.emplace_back(GetFullPathNameStr(*fileIt));
				}

				initFinish = true;
			}
		}
	}

	inline void AutoClean() {
		if (!autoClean) { return; }

		CleanCache();
	}

	// clean cache lower than given limit
	inline void CleanCache(bool forceClean = false, size_t memLimit = -1)  {
		if (preload.IsPreloading()) {
			return;
		}

		// must clean up if reaching limit
		const auto memoryUsage = GetMemoryUsageMB();

		forceClean |= SystemMemoryNotEnough();
		forceClean |= GetMemLimit(memoryLimit) <= memoryUsage;

		if (!forceClean) { return; }

		const bool bDefaultLimit = memLimit == static_cast<size_t>(-1);

		const auto tarMemLimit = forceClean && !bDefaultLimit
			? memLimit
			: memoryLimit / 2;

		gc.UpdateCleanVec();
		while (gc.AbleToClean() && tarMemLimit <= GetMemoryUsageMB()) {
			EraseUnused(gc.GetCleanItem().first);
		}
	}

	//------------
	// Preload
	//------------

	// Staging belongs to the worker until it finishes. Only the runtime
	// thread may merge textures, collect entries or inspect shader bindings.
	struct PreloadHandler {
		PreLoadList files;
		NeoPicPreload pending;
		std::thread worker;
		std::atomic<bool> loading = false;
		std::atomic<bool> ready = false;

		std::mutex mtx;
		std::condition_variable cv;
		LPRDATA rdPtr = nullptr;
		bool stopping = false;

		~PreloadHandler() { StopPreload(); }

		void ReplaceObject(LPRDATA object, LPRDATA replacement) {
			// Wait for any in-flight decode before releasing the runtime object.
			std::lock_guard lock(mtx);
			if (rdPtr == object) rdPtr = replacement;
		}
		void ResumePreload(LPRDATA object) {
			std::lock_guard lock(mtx);
			if (!rdPtr) rdPtr = object;
			cv.notify_all();
		}
		void StopPreload() {
			{
				std::lock_guard lock(mtx);
				stopping = true;
			}
			cv.notify_all();
			if (worker.joinable()) worker.join();
		}
		bool IsPreloading() const { return loading; }
		bool AbleToMerge() const { return !loading && ready; }
	} preload;

	inline void MergeLib();
	inline void PreloadLib(PreloadHandler* handler, const std::wstring& key) const;

	inline void StartPreloadProcess(LPRDATA rdPtr, FileList* pList,
		bool fullPath, const std::wstring& BasePath,
		const std::wstring& Key) {
		auto& handler = preload;
		if (handler.IsPreloading()) return;
		if (handler.AbleToMerge()) {
			MergeLib();
			// A nested event can start another job or destroy this caller.
			if (handler.worker.joinable() || ActiveObject(rdPtr) != rdPtr) return;
		}

		// Get real path
		FileList* list;
		FileList fullPathList;

		if (!fullPath) {
			GetFullPathByFileName(fullPathList, *pList, BasePath);
			list = &fullPathList;
		}
		else {
			list = pList;
		}

		handler.files.clear();
		handler.files.reserve(list->size());
		for (const auto& file : *list) {
			auto path = GetFullPathNameStr(file);
			if (!entries.contains(path)) handler.files.emplace_back(std::move(path));
		}

		handler.rdPtr = rdPtr;
		handler.stopping = false;
		handler.loading = true;
		handler.worker = std::thread(&NeoPicFusionLibrary::PreloadLib, this, &handler, Key);
	}
};

struct GlobalData {
#ifdef OFE_BITMAP_RASTER
	// Shared by synchronous blur actions on this application's runtime thread.
	std::vector<unsigned> blurScratch;
#endif
	ProcessHandle processHandle;
	bool bDX11 = false;
	bool bPreMulAlpha = false;
	NeoPicLibraryRegistry<NeoPicFusionLibrary> libraries;

#ifdef QUERY_VRAM
    DXGI* pDXGI = nullptr;
    VRAMUtilities* pVRAMU = nullptr;
#endif

	GlobalData() {
#ifdef QUERY_VRAM
        try {
            pDXGI = new DXGI;
            pVRAMU = new VRAMUtilities(pDXGI->pDXGIFactory.Get());
        } catch ([[maybe_unused]] D3DException& err) {
            delete pDXGI;
            pDXGI = nullptr;

            delete pVRAMU;
            pVRAMU = nullptr;
        }
#endif
	}

	~GlobalData() {
#ifdef QUERY_VRAM
		delete pVRAMU;
        delete pDXGI;
#endif
	}
};
