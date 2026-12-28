#pragma once

#include "NeoPicAnimation.h"
#include "JsonUtilities.h"

struct AnimationInterface : NeoPicAnimation {
	LPRDATA rdPtr = nullptr;

	NeoPicLibrarySource source;
	std::wstring basePath;
	std::wstring key;

	std::wstring fileName;

	explicit AnimationInterface(LPRDATA object) : rdPtr(object), objectCoef(object) {}
	~AnimationInterface() {
		StopAnimation();
	}

	inline void SetAnimationSource(const LPRDATA pLib, const std::wstring& basePath, const std::wstring& key) {
		source.Set(pLib);
		this->basePath = basePath;
		this->key = key;

		if (!this->basePath.empty() && this->basePath.back() != '\\') {
			this->basePath.push_back('\\');
		}
	}

	auto TextureLookup() const {
		return [this](const std::wstring& file, bool updateCurrent) -> NeoPicTextureHandle {
			if (updateCurrent) return rdPtr->pPicture->Source();
			const auto entry = LoadLib(rdPtr, source.Object(), (basePath + file).c_str(), key.c_str());
			return entry ? entry->Base() : nullptr;
		};
	}

	inline bool LoadAnimation(const LPCWSTR pFileName, const LPCTSTR pKey = L"") {
		JsonInterface JI;

		if (!LoadJsonFile(JI, pFileName, pKey)) {
			return false;
		}
		
		StopAnimation();

		try {
			fileName = pFileName;
			Start(JI.Get(), TextureLookup());
		} catch (std::exception& e) {
			const auto pErr = e.what();

#if !defined(RUN_ONLY)
			MSGBOX(ConvertStrToWStr(pErr));
#endif

			return false;
		}

		return true;
	}

	inline void StopAnimation() {
		// restore
		if (pA != nullptr && pA->GetAnimationInfo()->restore) {
			objectCoef.Restore();
		}

		fileName.clear();
		ResetPlayback();
	}

	struct ObjectCoef {
		// Run header
		LPRDATA rdPtr = nullptr;

		// External: params updated by fusion built-in actions
		int alpha = 0;
		std::uint32_t rgb = Animation_DefaultCoef;

		UCHAR newAlpha = 0;
		DWORD newRGBCoef = Animation_DefaultCoef;

		// Internal: params updated by object actions
		float angle = 0;
		AnimationFrameData::Scale scale;
		AnimationFrameData::HotSpot hotSpot;

		explicit ObjectCoef(LPRDATA object) : rdPtr(object) {}

		void UpdateExternal() {
			const auto objectAlpha = EffectUtilities::GetAlpha(rdPtr->rs.rsEffect, rdPtr->rs.rsEffectParam);
			const auto objectRGB = EffectUtilities::GetRGBCoef(rdPtr->rs.rsEffect, rdPtr->rs.rsEffectParam);
			if (newAlpha != objectAlpha || newRGBCoef != objectRGB) {
				alpha = objectAlpha;
				rgb = objectRGB;
			}
		}

		inline void UpdateInternal(const float angle) {
			this->angle = angle;
		}

		inline void UpdateInternal(const ZoomScale& zoomScale) {
			scale = AnimationFrameData::Scale(zoomScale.XScale, zoomScale.YScale);
		}

		inline void UpdateInternal(const int x, const int y, HotSpotPos hotSpotPos) {
			hotSpot = AnimationFrameData::HotSpot(x, y, hotSpotPos);
		}

		inline void Restore() {
			// External
			UpdateExternal();

			EffectUtilities::SetAlpha(rdPtr->rs.rsEffect, rdPtr->rs.rsEffectParam, static_cast<UCHAR>(alpha));
			EffectUtilities::SetRGBCoef(rdPtr->rs.rsEffect, rdPtr->rs.rsEffectParam, rgb);
			Zoom(rdPtr,
				static_cast<float>(scale.x),
				static_cast<float>(scale.y));

			// Internal
			Rotate(rdPtr, angle);
			::UpdateHotSpot(rdPtr,
				hotSpot.typeID,
				static_cast<int>(hotSpot.x), static_cast<int>(hotSpot.y));
		}
	};

	ObjectCoef objectCoef;

	inline void UpdateAnimation() {
		if (!AnimationValid() || !source.Object()) return;
		const auto animation = Advance(TextureLookup(), [&] { CallEvent(ONANIMATIONFINISHED); });
		if (!animation) return;

		const auto frame = animation->GetCurrentFrame();
		if (!animation->GetAnimationInfo()->updateCur) {
			const auto curFile = basePath + frame->file;
			const auto object = source.Object();
			if (object && (*rdPtr->FilePath != curFile || !object->pLib->Owns(rdPtr->pPicture->Entry()))) {
				LoadFromLib(rdPtr, reinterpret_cast<LPRO>(object), curFile.c_str(), key.c_str());
				if (pA != animation) return;
			}
		}

		objectCoef.UpdateExternal();
		const auto style = Compose(*frame, objectCoef.alpha, objectCoef.rgb, objectCoef.scale);
		objectCoef.newAlpha = style.alpha;
		objectCoef.newRGBCoef = style.rgb;

		EffectUtilities::SetAlpha(rdPtr->rs.rsEffect, rdPtr->rs.rsEffectParam, style.alpha);
		EffectUtilities::SetRGBCoef(rdPtr->rs.rsEffect, rdPtr->rs.rsEffectParam, style.rgb);
		Zoom(rdPtr, style.scaleX, style.scaleY);
		Rotate(rdPtr, style.angle);
		::UpdateHotSpot(rdPtr, HotSpotPos::CUSTOM, style.hotX, style.hotY);
	}
};
