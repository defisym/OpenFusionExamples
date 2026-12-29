#pragma once

#include <algorithm>
#include <functional>
#include <ranges>
#include <string_view>

// ------------
// Forward declaration
// ------------

inline void UpdateHotSpot(LPRDATA rdPtr, HotSpotPos Type, int X = 0, int Y = 0);

// ------------
// Lib object
// ------------

inline bool ObjIsLib(LPRDATA obj) {
	return obj && obj->rHo.hoIdentifier == IDENTIFIER && obj->isLib && obj->pLib;
}

inline std::wstring NeoPicLibraryName(LPRDATA rdPtr) {
	if (!rdPtr->rHo.hoOiList) return {};
	const auto* name = GetObjectName(rdPtr);
	const auto capacity = std::size(rdPtr->rHo.hoOiList->oilName);
	return {name, std::find(name, name + capacity, L'\0')};
}

inline void BindNeoPicLibrary(LPRDATA rdPtr, const EDITDATA& edit) {
	rdPtr->pLib = nullptr;
	if (!rdPtr->isLib) return;

	auto& app = *rdPtr->pData;
	auto& lib = app.libraries.GetOrCreate(NeoPicLibraryName(rdPtr),
		app.processHandle.hProcess, edit.autoClean, edit.memoryLimit, edit.sizeLimit);
	lib.RegisterInstance(rdPtr);
	rdPtr->pLib = &lib;
}

inline void UnbindNeoPicLibrary(LPRDATA rdPtr) {
	if (!rdPtr->pLib) return;
	rdPtr->pLib->UnregisterInstance(rdPtr);
	rdPtr->pLib = nullptr;
}

// Animation and nine-slice sources may outlive the selected Lib object.
// Resolve a live peer in the same library before each new load.
struct NeoPicLibrarySource {
	NeoPicFusionLibrary* library = nullptr;
	LPRDATA preferred = nullptr;

	void Set(LPRDATA object) {
		library = ObjIsLib(object) ? object->pLib : nullptr;
		preferred = library ? object : nullptr;
	}
	LPRDATA Object() const {
		return library ? library->ActiveObject(preferred) : nullptr;
	}
};

inline bool SetLocalPicture(LPRDATA rdPtr, NeoPicTextureHandle image) {
	if (rdPtr->HWA) image = NeoPicImageIOFusion::Promote(rdPtr, std::move(image));
	if (!image) return false;
	rdPtr->pPicture->SetLocal(std::move(image));
	return true;
}

// ------------
// Display object
// ------------

// ------------
// Get properties
// ------------

inline bool CanDisplay(LPRDATA rdPtr) {
	if (rdPtr->isLib || !rdPtr->pPicture) return false;
	const auto& image = rdPtr->pPicture->Source();
	return image && image->IsValid();
}

inline long GetHotSpotX(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->hotSpot.x : -1;
}

inline long GetHotSpotY(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->hotSpot.y : -1;
}

inline int GetOriginalWidth(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->pPicture->Source()->GetSize().width : -1;
}

inline int GetOriginalHeight(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->pPicture->Source()->GetSize().height : -1;
}

inline NeoPicRenderer::Transform PictureTransform(LPRDATA rdPtr) {
	return {rdPtr->zoomScale.XScale, rdPtr->zoomScale.YScale, rdPtr->angle,
		static_cast<int>(rdPtr->hotSpot.x), static_cast<int>(rdPtr->hotSpot.y), rdPtr->stretchQuality};
}

inline NeoPicRenderer::Size CurrentPictureSize(LPRDATA rdPtr) {
	if (!CanDisplay(rdPtr)) return {-1, -1};
	return PictureTransform(rdPtr).Scaled(rdPtr->pPicture->Source()->GetSize());
}

inline int GetCurrentWidth(LPRDATA rdPtr) {
	return CurrentPictureSize(rdPtr).width;
}

inline int GetCurrentHeight(LPRDATA rdPtr) {
	return CurrentPictureSize(rdPtr).height;
}

inline float GetXZoomScale(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->zoomScale.XScale : -1;
}

inline float GetYZoomScale(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->zoomScale.YScale : -1;
}

inline float GetAngle(LPRDATA rdPtr) {
	return CanDisplay(rdPtr) ? rdPtr->angle : -1;
}

inline std::wstring GetFileName(std::wstring& FilePath) {
	const auto pos = FilePath.find_last_of(L'\\') + 1;

	try {
		return FilePath.substr(pos, FilePath.size() - pos);
	}
	catch (...) {
		//return L"Invalid";
		return FilePath;
	}
}

inline void GetFileName(LPRDATA rdPtr) {
	*rdPtr->FileName = GetFileName(*rdPtr->FilePath);
}

inline std::wstring GetRelativeFilePath(std::wstring& FilePath, const std::wstring& BasePath) {	
	auto pos = BasePath.size();

	if (!(BasePath.ends_with(L'\\') || BasePath.ends_with(L'/'))) {
		pos += 1;
	}

	try {
		return FilePath.substr(pos, FilePath.size() - pos);
	}
	catch (...) {
		//return L"Invalid";
		return FilePath;
	}
}

// ------------
// Handle new picture
// ------------

inline void UpdateHoImgInfo(LPRDATA rdPtr) {
	if (!CanDisplay(rdPtr)) return;
	const auto size = rdPtr->pPicture->Source()->GetSize();
	UpdateHoImgInfo(rdPtr, size.width, size.height
		, rdPtr->zoomScale.XScale, rdPtr->zoomScale.YScale
		, rdPtr->hotSpotPos
		, rdPtr->hotSpot.x, rdPtr->hotSpot.y
		, rdPtr->angle);
}

inline void ReDisplay(LPRDATA rdPtr) {
	if (!rdPtr->isLib) {
		rdPtr->rc.rcChanged = true;

		UpdateHoImgInfo(rdPtr);
		FreeColMask(rdPtr->pColMask);
	}
}

// A library reload invalidates the size and collision mask of each display.
inline void RefreshPicture(LPRDATA rdPtr) {
	if (!rdPtr->pPicture->Changed()) return;
	rdPtr->pPicture->Refresh();
	ReDisplay(rdPtr);
}

inline void WithPictureBitmap(LPRDATA rdPtr, const NeoPicRenderer::BitmapCallback& callback) {
	RefreshPicture(rdPtr);
	const auto transform = PictureTransform(rdPtr);
	if (rdPtr->pRenderer->Select(*rdPtr->pPicture, transform))
		rdPtr->pRenderer->WithTransformedBitmap(*rdPtr->pPicture->Source(), transform, callback);
}

// reset default values, then call ReDisplay
inline void NewPic(LPRDATA rdPtr, LPRDATA Copy = nullptr) {
	if (Copy == nullptr) {
		if (!rdPtr->bLoadKeepAngle) {
			rdPtr->angle = 0;
		}
		rdPtr->zoomScale = { 1.0,1.0 };

		//rdPtr->hotSpotPos = HotSpotPos::MM;
		rdPtr->hotSpot = { 0,0 };
	}
	else {
		rdPtr->angle = Copy->angle;
		rdPtr->zoomScale = Copy->zoomScale;

		rdPtr->hotSpotPos = Copy->hotSpotPos;
		rdPtr->hotSpot = Copy->hotSpot;
	}

	UpdateHotSpot(rdPtr, rdPtr->hotSpotPos);

	ReDisplay(rdPtr);
}

// ------------
// Handle transfrom
// ------------

// Update real hot sopt
inline void UpdateHotSpot(LPRDATA rdPtr, int X, int Y) {
	rdPtr->hotSpot.x = X;
	rdPtr->hotSpot.y = Y;
}
inline void UpdateHotSpot(LPRDATA rdPtr, HotSpotPos Type, int X, int Y) {
	rdPtr->hotSpotPos = Type;

	if (!CanDisplay(rdPtr)) {
		if (Type == HotSpotPos::CUSTOM) {
			UpdateHotSpot(rdPtr, X, Y);
		}

		return;
	}

	const auto size = rdPtr->pPicture->Source()->GetSize();
	const auto width = static_cast<int>(size.width * rdPtr->zoomScale.XScale);
	const auto height = static_cast<int>(size.height * rdPtr->zoomScale.YScale);

	UpdateHotSpot(Type, width, height, X, Y);
	UpdateHotSpot(rdPtr, X, Y);

	ReDisplay(rdPtr);
}

inline void Zoom(LPRDATA rdPtr, float XScale, float YScale) {
	if (rdPtr->zoomScale == ZoomScale{ XScale, YScale }) {
		return;
	}

	rdPtr->zoomScale = { XScale ,YScale };

	ReDisplay(rdPtr);
}

inline void Rotate(LPRDATA rdPtr, float Angle) {
	if (rdPtr->angle == Angle) {
		return;
	}

	rdPtr->angle = Angle;

	ReDisplay(rdPtr);
}

// ------------
// Load functions
// ------------

// trigger clean up and retry loading
// usage: LoadWrapper(rdPtr, [&] () {});
inline void LoadWrapper(LPRDATA rdPtr, const std::function<void()>& opt) {
	try {
		opt();
	} catch ([[maybe_unused]]std::bad_alloc& e) {
		if (rdPtr->pLib) {
			rdPtr->pLib->preload.StopPreload();
			rdPtr->pLib->CleanCache(true);
		} else {
			// A local display has no owning library. Reclaim unused entries
			// under process memory pressure without cancelling unrelated jobs.
			rdPtr->pData->libraries.ForEach([](NeoPicFusionLibrary& lib) {
				lib.CleanCache(true);
			});
		}

		opt();
	}
}


inline void LoadFromFile(LPRDATA rdPtr, LPCWSTR FileName, LPCWSTR Key = L"") {
	const auto fullPath = GetFullPathNameStr(FileName);
	NeoPicTextureHandle image;
	LoadWrapper(rdPtr, [&] {
		image = NeoPicImageIOFusion::Load(rdPtr, fullPath.c_str(), Key, rdPtr->HWA);
	});
	if (!image) return;

	if (rdPtr->isLib) {
		rdPtr->pLib->UpdateLib(fullPath, GetFileHash(fullPath), image);
	} else {
		rdPtr->pPicture->SetLocal(image);
	}

	if (rdPtr->bLoadCallback) {
		// Nested load events get their own handle. A nested replacement or
		// erase takes precedence over the outer callback.
		auto& info = *rdPtr->pLoadCallbackInfo;
		auto previous = std::exchange(info, LoadCallbackInfo{FileName, image});
		CallEvent(ONLOADCALLBACK);
		auto result = std::exchange(info, std::move(previous)).texture;
		if (!info.texture) info.callbackFileName = FileName;
		if (result && result != image) {
			if (rdPtr->isLib) {
				const auto it = rdPtr->pLib->entries.find(fullPath);
				if (it != rdPtr->pLib->entries.end() && it->second.Base() == image)
					rdPtr->pLib->UpdateLib(fullPath, it->second.Hash, std::move(result));
			} else if (rdPtr->pPicture->Source() == image) {
				rdPtr->pPicture->SetLocal(std::move(result));
			}
		}
	}

	if (!rdPtr->isLib) {
		NewPic(rdPtr);
		*rdPtr->FilePath = FileName;
		*rdPtr->Key = Key;
		GetFileName(rdPtr);
	}
}

inline SurfaceLibValue* LoadLib(LPRDATA rdPtr, LPRDATA obj, LPCWSTR fileName, LPCWSTR key = L"") {
	if (!ObjIsLib(obj)) return nullptr;
	const auto path = GetFullPathNameStr(fileName);
	auto& lib = obj->pLib->entries;
	if (!lib.contains(path)) LoadFromFile(obj, fileName, key);
	auto it = lib.find(path);
	if (it == lib.end()) return nullptr;
	if (!obj->HWA || it->second.Base()->IsHardware()) return &it->second;

	// A low-memory retry can evict the slot. Keep the decoded pixels and
	// their original file hash alive and look up the slot again afterwards.
	const auto source = it->second.Base();
	const auto hash = it->second.Hash;
	NeoPicTextureHandle promoted;
	LoadWrapper(obj, [&] {
		promoted = NeoPicImageIOFusion::Promote(rdPtr, source);
	});
	if (!promoted) return nullptr;
	it = lib.find(path);
	if (it != lib.end() && it->second.Base() != source) return &it->second;
	return &obj->pLib->UpdateLib(path, hash, std::move(promoted));
}

inline void LoadFromLib(LPRDATA rdPtr, LPRO object, LPCWSTR FileName, LPCWSTR Key = L"") {
	const auto obj = reinterpret_cast<LPRDATA>(object);
	auto entry = LoadLib(rdPtr, obj, FileName, Key);
	if (!entry) return;

	if (!rdPtr->isLib) {
		rdPtr->pPicture->Attach(*entry);
		NewPic(rdPtr);
	} else if (rdPtr->pLib != obj->pLib) {
		const auto fullPath = GetFullPathNameStr(FileName);
		if (!rdPtr->pLib->entries.contains(fullPath)) {
			// Explicit imports between named libraries get independent pixels.
			auto copy = NeoPicImageIOFusion::Clone(rdPtr, entry->Base());
			if (!copy) return;
			rdPtr->pLib->UpdateLib(fullPath, entry->Hash, std::move(copy));
		}
	}

	*rdPtr->FilePath = FileName;
	*rdPtr->Key = Key;

	GetFileName(rdPtr);
}

inline void LoadFromLib(LPRDATA rdPtr, int Fixed, LPCWSTR FileName, LPCWSTR Key = L"") {
	return LoadFromLib(rdPtr, LproFromFixed(rdPtr, Fixed), FileName, Key);
}

inline void LoadFromDisplay(LPRDATA rdPtr, LPRO object, bool CopyCoef = false) {
	const LPRDATA obj = (LPRDATA)object;

	if (!obj || obj->rHo.hoIdentifier != IDENTIFIER) {
		return;
	}

	if (!CanDisplay(obj)) return;
	if (auto entry = obj->pPicture->Entry()) {
		rdPtr->pPicture->Attach(*entry);
	} else if (!SetLocalPicture(rdPtr, NeoPicImageIOFusion::Clone(rdPtr, obj->pPicture->Source()))) {
		return;
	}

	*rdPtr->FileName = *obj->FileName;
	*rdPtr->FilePath = *obj->FilePath;
	*rdPtr->Key = *obj->Key;

	NewPic(rdPtr, CopyCoef ? obj : nullptr);
}

inline void LoadFromDisplay(LPRDATA rdPtr, int Fixed, bool CopyCoef = false) {
	return LoadFromDisplay(rdPtr, LproFromFixed(rdPtr, Fixed), CopyCoef);
}

// Consume an owned Surface instead of cloning it (including on failure).
constexpr DWORD LoadFromPointerFlags_TakeOwnership = 0x2;
constexpr auto LoadFromPointerFlags_NoFullPath = 0b0000'0000'0000'0000'0000'0000'0000'0001;

inline void LoadFromPointer(LPRDATA rdPtr, LPCWSTR pFileName, LPSURFACE pSf
	, DWORD dwFlags = 0) {
	auto image = (dwFlags & LoadFromPointerFlags_TakeOwnership)
		? NeoPicTextureFusion::Adopt(pSf)
		: NeoPicImageIOFusion::Clone(rdPtr, pSf);
	if (!image) return;

	const auto bNoFullPath = dwFlags & LoadFromPointerFlags_NoFullPath;
	const auto fullPath = bNoFullPath
		? std::wstring(pFileName)
		: GetFullPathNameStr(pFileName);

	if (rdPtr->isLib) {
		rdPtr->pLib->UpdateLib(fullPath, fullPath, std::move(image));
	}
	else {
		if (!SetLocalPicture(rdPtr, std::move(image))) return;
		NewPic(rdPtr);

		*rdPtr->FilePath = fullPath + L"\\" + L"LoadFromPointer";
		*rdPtr->Key = L"";

		GetFileName(rdPtr);
	}
}

inline LPSURFACE GetSurfacePointer(LPRDATA rdPtr, const std::wstring& FilePath, const std::wstring& Key) {
	if (!rdPtr->isLib) return NeoPicTextureFusion::Native(rdPtr->pPicture->Source());
	const auto entry = LoadLib(rdPtr, rdPtr, FilePath.c_str(), Key.c_str());
	return entry ? NeoPicTextureFusion::Native(entry->Base()) : nullptr;
}

inline void NeoPicFusionLibrary::MergeLib() {
	auto& handler = preload;
	if (!handler.AbleToMerge() || !handler.rdPtr) return;
	// Route the event to the initiating instance or its surviving peer,
	// even when another instance reaches HandleRunObject first.
	const auto rdPtr = handler.rdPtr;
	if (handler.worker.joinable()) handler.worker.join();
	handler.ready = false;
	CleanCache();
	Merge(handler.pending);
	CallEvent(ONPRELOADCOMPLETE);
}

inline void NeoPicFusionLibrary::PreloadLib(PreloadHandler* handler, const std::wstring& key) const {
	SurfaceMemUsage staged;
	const auto limit = GetMemLimit(memoryLimit) / 2;
	try {
		for (const auto& path : handler->files) {
			const auto pendingMB = (std::max)(staged.estimateRAMSizeMB, staged.estimateVRAMSizeMB);
			if (limit <= pendingMB + GetMemoryUsageMB() || SystemMemoryNotEnough()) break;

			std::unique_lock lock(handler->mtx);
			handler->cv.wait(lock, [&] { return handler->stopping || handler->rdPtr; });
			if (handler->stopping) break;
			if (handler->pending.contains(path)) continue;
			auto image = NeoPicImageIOFusion::Load(handler->rdPtr, path.c_str(), key.c_str(), false);
			if (!image) continue;
			staged += image->GetEstimateMemUsage();
			handler->pending.try_emplace(path, GetFileHash(path), std::move(image));
		}
	} catch (const std::bad_alloc&) {
		// Publish the completed prefix and let the runtime reclaim unused entries.
	}

	std::lock_guard lock(handler->mtx);
	if (handler->stopping) handler->pending.clear();
	handler->ready = !handler->stopping;
	handler->loading = false;
}
