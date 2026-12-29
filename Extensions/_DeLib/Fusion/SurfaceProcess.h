#pragma once

#include "SurfaceOps.h"
#ifdef OFE_BITMAP_RASTER
#include "FusionPixelView.h"
#else
#include "../Graphics/StackBlur.h"
#endif
#include "../Graphics/BlurWorkers.h"
#include <algorithm>
#include <thread>
#include <vector>

// ------------------------
// Pixel
// ------------------------

struct RGBA {
	double r;
	double g;
	double b;
	double a;
};

inline RGBA Range(RGBA A) {
	A.r = Range(A.r, 0.0, 255.0);
	A.g = Range(A.g, 0.0, 255.0);
	A.b = Range(A.b, 0.0, 255.0);
	A.a = Range(A.a, 0.0, 255.0);

	return A;
}

inline RGBA operator +(RGBA A, const RGBA& B) {
	A.r += B.r;
	A.g += B.g;
	A.b += B.b;
	A.a += B.a;

	return A;
}

inline RGBA operator -(RGBA A, const RGBA& B) {
	A.r -= B.r;
	A.g -= B.g;
	A.b -= B.b;
	A.a -= B.a;

	return A;
}

inline RGBA operator +=(const RGBA& A, const RGBA& B) {
	return A + B;
}

inline RGBA operator -=(const RGBA& A, const RGBA& B) {
	return A - B;
}

inline RGBA operator *(RGBA A, double B) {
	A.r = A.r * B;
	A.g = A.g * B;
	A.b = A.b * B;
	A.a = A.a * B;

	return A;
}

inline RGBA operator *(double B, const RGBA& A) {
	return A * B;
}

inline RGBA operator *(const RGBA& A, int B) {
	return A * static_cast<double>(B);
}

inline RGBA operator *(int B, const RGBA& A) {
	return A * B;
}

inline RGBA operator /(RGBA A, double B) {
	A.r = A.r / B;
	A.g = A.g / B;
	A.b = A.b / B;
	A.a = A.a / B;

	return A;
}

inline RGBA operator /(double B, const RGBA& A) {
	return A / B;
}

inline RGBA operator /(const RGBA& A, int B) {
	return A / static_cast<double>(B);
}

inline RGBA operator /(int B, const RGBA& A) {
	return A / B;
}

inline RGBA operator >>(RGBA A, int B) {
	A.r = static_cast<double>(static_cast<int>(A.r) >> B);
	A.g = static_cast<double>(static_cast<int>(A.g) >> B);
	A.b = static_cast<double>(static_cast<int>(A.b) >> B);
	A.a = static_cast<double>(static_cast<int>(A.a) >> B);

	return A;
}

//Free collision mask

// ------------------
// Blur
// ------------------

//Get Valid Scale
inline void GetValidScale(float* scale) {
	*scale = (std::max)(1.0f, *scale);
	return;
}

//Get Max supported thread of current CPU
inline void GetMaximumDivide(int* divide) {
	int Max = std::thread::hardware_concurrency();

	if (*divide == -1) {
		*divide = Max;
	}
	else {
		*divide = (std::max)(1, (std::min)(*divide, Max));
	}
	return;
}

// Keep the scaled surface alive until both planes have been unlocked.
inline bool StackBlur(LPSURFACE source, int radius, float scale, int divide,
	std::vector<unsigned>* scratch = nullptr) {
	if (!source || !source->IsValid()) return false;
	radius = std::clamp(radius, 0, 254);
	GetValidScale(&scale);
	const int ow = source->GetWidth(), oh = source->GetHeight();
	const int w = (std::max)(1, int(ow / scale)), h = (std::max)(1, int(oh / scale));
	const bool alpha = source->HasAlpha();
	cSurface reduced;
	auto* bitmap = source;
	if (scale != 1) {
		reduced.Clone(*source, w, h);
		if (!reduced.IsValid() || reduced.GetWidth() != w || reduced.GetHeight() != h ||
			(alpha && !reduced.HasAlpha())) return false;
		bitmap = &reduced;
	}
	try {
#ifdef OFE_BITMAP_RASTER
		using ofe::graphics::Raster;
		FusionPixelView view(bitmap);
		const auto count = radius ? Raster::BlurScratchSize(view, divide) : 0;
		if (scratch && scratch->size() < count) scratch->resize(count);
		if (!Raster::StackBlur(view, radius, divide,
			scratch ? std::span<unsigned>(*scratch) : std::span<unsigned>{})) return false;
#else
		// Header-only SDK consumers can still borrow external 24-bit DIBs.
		auto lock = GetSfCoef(bitmap);
		if (!lock.pData || (lock.byte != 3 && lock.byte != 4) || (alpha && !lock.pAlphaData)) return false;
		const int workers = ofe::graphics::BlurWorkers(divide, w, h);
		ofe::graphics::detail::Blur(w, h, radius, workers, {}, (std::min)(workers, h),
			[&](int y, unsigned* row) {
				for (int x = 0; x < w; ++x) {
					const unsigned a = alpha ? *GetAlphaPixelAddress(w,h,x,y,lock) : 255;
					row[x] = a << 24;
					std::memcpy(row+x, GetPixelAddress(w,h,x,y,lock), 3);
				}
				return row;
			},
			[&](int x, int y, unsigned pixel) {
				std::memcpy(GetPixelAddress(w,h,x,y,lock), &pixel, 3);
				if (alpha) *GetAlphaPixelAddress(w,h,x,y,lock) = BYTE(pixel >> 24);
			});
#endif
	} catch (...) {
		return false;
	}
	if (bitmap != source) source->Clone(reduced, ow, oh);
	return source->IsValid() && source->GetWidth() == ow && source->GetHeight() == oh &&
		(!alpha || source->HasAlpha());
}

// dst transparent -> src alpha
// TODO: BOP_BLEND_REPLACETRANSP ?
inline bool MixAlpha(LPSURFACE pSrc, int srcX, int srcY, int srcWidth, int srcHeight
	, LPSURFACE pDst, const int destX, const int destY) {
	if (!pSrc->HasAlpha()) { return false; }
	if (!pDst->HasAlpha()) { pDst->CreateAlpha(); }

	// source ceof
	const auto srcCoef = GetSfCoef(pSrc);
	if (srcCoef.pData == nullptr || srcCoef.pAlphaData == nullptr) {
		return false;
	}

	// dst coef
	const auto dstCoef = GetSfCoef(pDst);
	if (dstCoef.pData == nullptr || dstCoef.pAlphaData == nullptr) {
		return false;
	}

	// source ceof
	const int widthS = pSrc->GetWidth();
	const int heightS = pSrc->GetHeight();

	const BYTE* pAlphaDataS = srcCoef.pAlphaData;
	const int alphaPitchS = srcCoef.alphaPitch;
	int alphaSzS = srcCoef.alphaSz;
	const int alphaByteS = srcCoef.alphaByte;

	// dst coef
	const int widthD = pDst->GetWidth();
	const int heightD = pDst->GetHeight();

	BYTE* pAlphaDataD = dstCoef.pAlphaData;
	const int alphaPitchD = dstCoef.alphaPitch;
	int alphaSzD = dstCoef.alphaSz;
	const int alphaByteD = dstCoef.alphaByte;

	// protect data range
	//	┌──────┐
	//	│  ┌───┼───┐
	//	└──┼───┘   │
	//	   └───────┘
	//	Left is source, left top is [ destX, destY ], right is dest
	//	Only the intersect part is valid

	auto range = [](const int inputV, const int minV, const int maxV) {
		return (std::min)(maxV, (std::max)(minV, inputV));
	};

	// valid src range
	const auto actualSrcX = range(srcX, 0, widthS);
	const auto actualSrcY = range(srcY, 0, heightS);

	const auto actualWidth = range(srcX + srcWidth, 0, widthS);
	const auto actualHeight = range(srcY + srcHeight, 0, heightS);

	// valid dst range
	auto startX = range(actualSrcX + destX, 0, widthD) - destX;
	startX = (std::max)(startX, actualSrcX);

	auto endX = range(actualWidth + destX, 0, widthD) - destX;
	endX = (std::min)(endX, actualWidth);

	auto startY = range(actualSrcY + destY, 0, heightD) - destY;
	startY = (std::max)(startY, actualSrcY);

	auto endY = range(actualHeight + destY, 0, heightD) - destY;
	endY = (std::min)(endY, actualHeight);

	for (int y = startY; y < endY; y++) {
		for (int x = startX; x < endX; x++) {
			const auto dstX = x + destX;
			const auto dstY = y + destY;

			const auto alphaOffsetS = y * alphaPitchS + x * alphaByteS;
			const auto alphaOffsetD = dstY * alphaPitchD + dstX * alphaByteD;

			const BYTE* alphaPixelS = pAlphaDataS + alphaOffsetS;
			BYTE* alphaPixelD = pAlphaDataD + alphaOffsetD;

			const auto src = 1.0 - alphaPixelS[0] / 255.0;
			const auto dst = 1.0 - alphaPixelD[0] / 255.0;
			const auto result = (1.0 - src * dst) * 255;

			alphaPixelD[0] = static_cast<BYTE>(result);
		}
	}

	return true;
}

inline bool MixAlpha(LPSURFACE pSrc, LPSURFACE pDst, int destX, int destY) {
	return MixAlpha(pSrc, 0, 0, pSrc->GetWidth(), pSrc->GetHeight()
		, pDst, destX, destY);
}
