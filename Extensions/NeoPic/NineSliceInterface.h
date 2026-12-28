#pragma once

#include "NeoPicNineSlice.h"
#include "JsonUtilities.h"

struct NineSliceInterface {
	LPRDATA rdPtr = nullptr;

	NeoPicLibrarySource source;
	std::wstring basePath;
	std::wstring key;

	std::shared_ptr<NeoPicNineSlice> pNineSlice;
	std::wstring fileName;

	explicit NineSliceInterface(const LPRDATA rdPtr) {
		this->rdPtr = rdPtr;
	}

	inline void SetNineSliceSource(const LPRDATA pLib, const std::wstring& basePath, const std::wstring& key) {
		if (pNineSlice) pNineSlice->ResetReference();
		source.Set(pLib);
		this->basePath = basePath;
		this->key = key;

		if (!this->basePath.empty() && this->basePath.back() != '\\') {
			this->basePath.push_back('\\');
		}
	}

	inline bool LoadNineSlice(const LPCWSTR pFileName, const LPCTSTR pKey = L"") {
		JsonInterface JI;

		if (!LoadJsonFile(JI, pFileName, pKey)) {
			return false;
		}

		ResetNineSlice();

		try {
			fileName = pFileName;
			pNineSlice = std::make_shared<NeoPicNineSlice>(JI.Get());
		} catch (std::exception& e) {
			const auto pErr = e.what();

#if !defined(RUN_ONLY)
			MSGBOX(ConvertStrToWStr(pErr));
#endif

			return false;
		}

		return true;
	}

	inline void ResetNineSlice() {
		if (pNineSlice) pNineSlice->ResetReference();
		pNineSlice.reset();
	}

	inline void Render() {
		if (!CanDisplay(rdPtr) || !pNineSlice || !source.library) return;

		const auto transform = PictureTransform(rdPtr);
		const auto requested = transform.Scaled(rdPtr->pPicture->Source()->GetSize());
		// Loading a tile can fire a Fusion event that replaces the definition.
		const auto current = pNineSlice;
		auto result = current->Render(*rdPtr->pRenderer, requested, transform,
			[&](const std::wstring& file) {
				return LoadLib(rdPtr, source.Object(), (basePath + file).c_str(), key.c_str());
			});
		if (current != pNineSlice || !result.image) return;

		rdPtr->pPicture->SetLocal(std::move(result.image));
		rdPtr->zoomScale = {result.scaleX, result.scaleY};
		ReDisplay(rdPtr);
		rdPtr->hotSpot.x = rdPtr->rHo.hoImgXSpot;
		rdPtr->hotSpot.y = rdPtr->rHo.hoImgYSpot;
	}
};
