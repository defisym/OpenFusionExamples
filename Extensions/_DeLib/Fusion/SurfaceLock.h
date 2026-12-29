#pragma once

#include "ccxhdr.h"
#include "Surface.h"
#ifdef OFE_BITMAP_RASTER
#include "../Graphics/Bitmap.h"
#endif
#include <utility>
#include <climits>

// Owned DIBs use BGRX with a separate Fusion alpha plane. Borrowed
// surfaces retain their native pitch and depth.
inline constexpr int FusionBitmapDepth = 32;

// Fusion stores alpha separately. A 32-bit color lock alone is BGRX, not BGRA.

struct SfCoef {
	mutable BYTE* pData = nullptr;
	int pitch = 0;
	int byte = 0;
	int sz = 0;

	mutable BYTE* pAlphaData = nullptr;
	int alphaPitch = 0;
	int alphaByte = 0;
	int alphaSz = 0;

	SfCoef() = default;
	SfCoef(const SfCoef&) = delete;
	SfCoef& operator=(const SfCoef&) = delete;
	~SfCoef() { unlock(); }

	bool lockAlpha(LPSURFACE src);

	LPSURFACE Surface() const noexcept { return surface; }
	SfCoef(SfCoef&& other) noexcept { *this = std::move(other); }
	SfCoef& operator=(SfCoef&& other) noexcept {
		if (this == &other) return *this;
		unlock();
		pData = std::exchange(other.pData, nullptr);
		pitch = std::exchange(other.pitch, 0);
		byte = std::exchange(other.byte, 0);
		sz = std::exchange(other.sz, 0);
		pAlphaData = std::exchange(other.pAlphaData, nullptr);
		alphaPitch = std::exchange(other.alphaPitch, 0);
		alphaByte = std::exchange(other.alphaByte, 0);
		alphaSz = std::exchange(other.alphaSz, 0);
		surface = std::exchange(other.surface, nullptr);
		lockedBuffer = std::exchange(other.lockedBuffer, nullptr);
		alphaLocked = std::exchange(other.alphaLocked, false);
		return *this;
	}

private:
	// The surface is borrowed and must outlive the lock.
	mutable LPSURFACE surface = nullptr;
	mutable BYTE* lockedBuffer = nullptr;
	mutable bool alphaLocked = false;

	static bool ValidPitch(int pitch, int height, int width, int bytes) {
		if (height <= 0 || width <= 0 || bytes <= 0 || pitch == INT_MIN) return false;
		const int stride = pitch < 0 ? -pitch : pitch;
		return width <= stride / bytes && stride <= INT_MAX / height;
	}
	void unlock() const;

	friend SfCoef GetSfCoef(LPSURFACE);
	friend SfCoef GetSfAlphaCoef(LPSURFACE);
	friend void ReleaseSfCoef(LPSURFACE, const SfCoef&);
};

#ifdef OFE_BITMAP_RASTER
// Fusion locks BGR and alpha in opposite row orders.
inline ofe::graphics::Bitmap BitmapView(const SfCoef& c, int width, int height) {
	return {c.pData, c.pAlphaData ? c.pAlphaData + (height-1)*c.alphaPitch : nullptr,
		width, height, c.pitch, -c.alphaPitch, c.byte};
}
#endif

// ------------------------
// Sf Coef
// ------------------------

//dec2rgb
#define DEC2RGB(DEC) RGB(((DEC) >> 16), ((DEC) >> 8) & 0xff, (DEC) & 0xff)

inline bool SfCoef::lockAlpha(LPSURFACE src) {
	if (!src || !src->HasAlpha()) return false;
	if (alphaLocked || (lockedBuffer && surface != src)) return false;

	pAlphaData = src->LockAlpha();
	if (!pAlphaData) return false;
	surface = src;
	alphaLocked = true;
	const int height = src->GetHeight();
	alphaPitch = src->GetAlphaPitch();
	if (!ValidPitch(alphaPitch, height, src->GetWidth(), 1)) {
		src->UnlockAlpha();
		alphaLocked = false;
		pAlphaData = nullptr;
		if (!lockedBuffer) surface = nullptr;
		return false;
	}
	if (alphaPitch < 0) {
		alphaPitch = -alphaPitch;
		pAlphaData -= alphaPitch * (height - 1);
	}
	alphaSz = alphaPitch * height;
	alphaByte = 1;
	return true;
}

inline void SfCoef::unlock() const {
	if (!surface) return;
	if (alphaLocked) surface->UnlockAlpha();
	if (lockedBuffer) surface->UnlockBuffer(lockedBuffer);
	pData = pAlphaData = lockedBuffer = nullptr;
	alphaLocked = false;
	surface = nullptr;
}

inline SfCoef GetSfCoef(LPSURFACE pSf) {
	SfCoef coef;
	if (!pSf) return coef;

	coef.lockedBuffer = (BYTE*)pSf->LockBuffer();
	if (!coef.lockedBuffer) return coef;
	coef.surface = pSf;

	// Keep the original lock address for UnlockBuffer on bottom-up surfaces.
	const int height = pSf->GetHeight();
	coef.pData = coef.lockedBuffer;
	coef.pitch = pSf->GetPitch();
	coef.byte = pSf->GetDepth() >> 3;
	if (!SfCoef::ValidPitch(coef.pitch, height, pSf->GetWidth(), coef.byte)) return {};
	if (coef.pitch < 0) {
		coef.pitch = -coef.pitch;
		coef.pData -= coef.pitch * (height - 1);
	}
	coef.sz = coef.pitch * height;
	coef.lockAlpha(pSf);
	return coef;
}

inline SfCoef GetSfAlphaCoef(LPSURFACE pSf) {
	SfCoef coef;
	coef.lockAlpha(pSf);
	return coef;
}

// Allow early release before the caller modifies or destroys the surface.
inline void ReleaseSfCoef(LPSURFACE pSf, const SfCoef& coef) {
	if (coef.surface == pSf) coef.unlock();
}

inline BYTE* GetPixelAddress(int width, int height, int x, int y, const SfCoef& coef) {
	const auto offset = y * coef.pitch + x * coef.byte;
	BYTE* srcPixel = coef.pData + offset;

	return srcPixel;
}

inline BYTE* GetAlphaPixelAddress(int width, int height, int x, int y, const SfCoef& coef) {
	const auto alphaOffset = (height - 1 - y) * coef.alphaPitch + x * coef.alphaByte;
	BYTE* alphaPixel = coef.pAlphaData + alphaOffset;

	return alphaPixel;
}
