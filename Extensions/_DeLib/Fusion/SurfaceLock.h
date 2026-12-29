#pragma once

#include "ccxhdr.h"
#include "Surface.h"
#ifdef OFE_BITMAP_RASTER
#include "../Graphics/Bitmap.h"
#endif

// Fusion stores alpha separately. A 32-bit color lock alone is BGRX, not BGRA.

struct SfCoef {
	BYTE* pData = nullptr;
	int pitch = 0;
	int byte = 0;
	int sz = 0;

	BYTE* pAlphaData = nullptr;
	int alphaPitch = 0;
	int alphaByte = 0;
	int alphaSz = 0;

	SfCoef() = default;
	SfCoef(const SfCoef&) = delete;
	SfCoef& operator=(const SfCoef&) = delete;
	~SfCoef() { unlock(); }

	bool lockAlpha(LPSURFACE src);

private:
	// The surface is borrowed and must outlive the lock.
	mutable LPSURFACE surface = nullptr;
	BYTE* lockedBuffer = nullptr;
	bool alphaLocked = false;

	// Only the factories may transfer ownership when returning by value.
	SfCoef(SfCoef&& other) noexcept
		: pData(other.pData), pitch(other.pitch), byte(other.byte), sz(other.sz),
		  pAlphaData(other.pAlphaData), alphaPitch(other.alphaPitch),
		  alphaByte(other.alphaByte), alphaSz(other.alphaSz),
		  surface(other.surface), lockedBuffer(other.lockedBuffer), alphaLocked(other.alphaLocked) {
		other.surface = nullptr;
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
	if (coef.pitch < 0) {
		coef.pitch = -coef.pitch;
		coef.pData -= coef.pitch * (height - 1);
	}
	coef.sz = coef.pitch * height;
	coef.byte = pSf->GetDepth() >> 3;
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
