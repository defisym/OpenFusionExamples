#pragma once

#include "SurfaceOps.h"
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

//Stack Blur
#define STACK_BLUR_ALPHA

#ifdef OFE_BITMAP_RASTER
inline void StackBlur(const LPSURFACE pSrc, int radius, float scale, int divide,
	std::vector<unsigned>* scratch = nullptr) {
#elif defined(_NO_REF)
inline void StackBlur(const LPSURFACE pSrc, int radius, float scale, int divide) {
#else
inline void StackBlur(LPSURFACE& pSrc, int radius, float scale, int divide) {
#endif // _NO_REF
	//获取参数
	constexpr auto SB_MIN_RADIUS = 0;
	constexpr auto SB_MAX_RADIUS = 254;

	radius = (std::min)(SB_MAX_RADIUS, (std::max)(SB_MIN_RADIUS, radius));

	GetValidScale(&scale);

	//Dimensions
	int owidth = pSrc->GetWidth(), oheight = pSrc->GetHeight();
	int width = (std::max)(1, int(owidth / scale));
	int height = (std::max)(1, int(oheight / scale));
	divide = ofe::graphics::BlurWorkers(divide, width, height);

	// 降采样
	LPSURFACE img = pSrc;

	const auto bScale = scale != 1.0f;

	if (bScale) {
		// Clone creates a new implementation with the source depth and alpha.
		img = new cSurface;
		img->Clone(*pSrc, width, height);
	}

	//Lock buffer, get pitch etc.
	auto coef = GetSfCoef(img);
	if (coef.pData == nullptr) {
		if (bScale) { delete img;	}

		return;
	}

#ifdef OFE_BITMAP_RASTER
	const auto bitmap = BitmapView(coef, width, height);
	const auto count = radius && scratch ? ofe::graphics::BlurScratchSize(bitmap, divide) : 0;
	if (count && scratch->size() < count) {
		try {
			*scratch = std::vector<unsigned>(count);
		} catch (const std::bad_alloc&) {
			scratch = nullptr;
		}
	}
	if ((!img->HasAlpha() || coef.pAlphaData)
		&& ofe::graphics::BlurBitmap(bitmap, radius, divide,
			scratch ? scratch->data() : nullptr, scratch ? scratch->size() : 0)) {
		ReleaseSfCoef(img, coef);
		if (bScale) {
			pSrc->Clone(*img, owidth, oheight);
			delete img;
		}
		return;
	}
#endif

	static unsigned short const stackblur_mul[255] =
	{
			512,512,456,512,328,456,335,512,405,328,271,456,388,335,292,512,
			454,405,364,328,298,271,496,456,420,388,360,335,312,292,273,512,
			482,454,428,405,383,364,345,328,312,298,284,271,259,496,475,456,
			437,420,404,388,374,360,347,335,323,312,302,292,282,273,265,512,
			497,482,468,454,441,428,417,405,394,383,373,364,354,345,337,328,
			320,312,305,298,291,284,278,271,265,259,507,496,485,475,465,456,
			446,437,428,420,412,404,396,388,381,374,367,360,354,347,341,335,
			329,323,318,312,307,302,297,292,287,282,278,273,269,265,261,512,
			505,497,489,482,475,468,461,454,447,441,435,428,422,417,411,405,
			399,394,389,383,378,373,368,364,359,354,350,345,341,337,332,328,
			324,320,316,312,309,305,301,298,294,291,287,284,281,278,274,271,
			268,265,262,259,257,507,501,496,491,485,480,475,470,465,460,456,
			451,446,442,437,433,428,424,420,416,412,408,404,400,396,392,388,
			385,381,377,374,370,367,363,360,357,354,350,347,344,341,338,335,
			332,329,326,323,320,318,315,312,310,307,304,302,299,297,294,292,
			289,287,285,282,280,278,275,273,271,269,267,265,263,261,259
	};

	static unsigned char const stackblur_shr[255] =
	{
			9, 11, 12, 13, 13, 14, 14, 15, 15, 15, 15, 16, 16, 16, 16, 17,
			17, 17, 17, 17, 17, 17, 18, 18, 18, 18, 18, 18, 18, 18, 18, 19,
			19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 20, 20, 20,
			20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 20, 21,
			21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 21,
			21, 21, 21, 21, 21, 21, 21, 21, 21, 21, 22, 22, 22, 22, 22, 22,
			22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22,
			22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 22, 23,
			23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23,
			23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23,
			23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23, 23,
			23, 23, 23, 23, 23, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24,
			24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24,
			24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24,
			24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24,
			24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24, 24
	};

	int t_width = width / divide;
	int t_height = height / divide;

#ifdef STACK_BLUR_ALPHA
	bool bBlurAlpha = false;

	auto GetStride = [&](bool dir) {
		return dir
			? (bBlurAlpha
				? coef.alphaPitch
				: coef.pitch)
			: (bBlurAlpha
				? coef.alphaByte
				: coef.byte);
	};
#else
	auto GetStride = [&](bool dir) {
		return dir ? coef.pitch : coef.byte;
	};
#endif // STACK_BLUR_ALPHA

	using PixelGetter = std::function<RGBA(BYTE* src, int src_offset)>;
	using PixelSetter = std::function<void(RGBA src, BYTE* des, int des_offset)>;

	PixelGetter normalGetter = [](BYTE* src, int src_offset) {
		return RGBA{ (double)src[src_offset + 2], (double)src[src_offset + 1], (double)src[src_offset + 0], 0 };
	};
	PixelSetter normalSetter = [](const RGBA& src, BYTE* des, int des_offset) {
		des[des_offset + 2] = (BYTE)src.r;
		des[des_offset + 1] = (BYTE)src.g;
		des[des_offset + 0] = (BYTE)src.b;
	};

#ifdef STACK_BLUR_ALPHA
	PixelGetter alphaGetter = [](BYTE* src, int src_offset) {
		return RGBA{ (double)src[src_offset + 0], 0, 0, 0 };
	};
	PixelSetter alphaSetter = [](const RGBA& src, BYTE* des, int des_offset) {
		des[des_offset + 0] = (BYTE)src.r;
	};
#endif // STACK_BLUR_ALPHA

	auto StackBlur1DFilter = [=](BYTE* src, BYTE* des,
		int size, bool dir,
		const PixelGetter& getter, const PixelSetter& setter) {
		int div = radius * 2 + 1;
		int sizem = size - 1;

		int stride = GetStride(dir);
		int o_stride = GetStride(!dir);

		int src_offset = 0;
		int des_offset = 0;

		int mul_sum = stackblur_mul[radius];
		char shr_sum = stackblur_shr[radius];

		RGBA Sum = { 0,0,0,0 };
		RGBA Sum_In = { 0,0,0,0 };
		RGBA Sum_Out = { 0,0,0,0 };
		RGBA* stack = (RGBA*)malloc(sizeof(RGBA) * (div));

		for (int i = 0; i <= radius; i++) {
			int stack_offset = i;
			//RGBA src_pixel = { (double)src[2],(double)src[1],(double)src[0],0 };
			RGBA src_pixel = getter(src, 0);

			stack[stack_offset] = src_pixel;
			Sum = Sum + src_pixel * (i + 1);
			Sum_Out = Sum_Out + src_pixel;
		}

		src_offset = 0;

		for (int i = 1; i <= radius; i++) {
			if (i <= sizem) {
				src_offset += stride;
			}

			int stack_offset = i + radius;
			//RGBA src_pixel = { (double)src[src_offset + 2],(double)src[src_offset + 1],(double)src[src_offset + 0],0 };
			RGBA src_pixel = getter(src, src_offset);

			stack[stack_offset] = src_pixel;
			Sum = Sum + src_pixel * (radius + 1 - i);
			Sum_In = Sum_In + src_pixel;
		}

		int sp = radius;
		int xp = radius;

		if (xp > sizem) {
			xp = sizem;
		}

		src_offset = xp * stride;
		des_offset = 0;

		for (int i = 0; i < size; i++) {
			RGBA des_pixel = (Sum * mul_sum) >> shr_sum;

			//des[des_offset + 2] = (BYTE)des_pixel.r;
			//des[des_offset + 1] = (BYTE)des_pixel.g;
			//des[des_offset + 0] = (BYTE)des_pixel.b;

			setter(des_pixel, des, des_offset);

			des_offset += stride;

			Sum = Sum - Sum_Out;

			int stack_offset = sp + div - radius;
			if (stack_offset >= div) {
				stack_offset -= div;
			}
			Sum_Out = Sum_Out - stack[stack_offset];

			if (xp < sizem) {
				src_offset += stride;
				xp++;
			}

			//RGBA src_pixel = { (double)src[src_offset + 2],(double)src[src_offset + 1],(double)src[src_offset + 0],0 };
			RGBA src_pixel = getter(src, src_offset);
			stack[stack_offset] = src_pixel;

			Sum_In = Sum_In + src_pixel;
			Sum = Sum + Sum_In;

			sp++;

			if (sp >= div) {
				sp = 0;
			}

			stack_offset = sp;

			Sum_Out = Sum_Out + stack[stack_offset];
			Sum_In = Sum_In - stack[stack_offset];
		}

		free(stack);
	};

	auto Filter1D = [&](BYTE* src, int it_size, int filter_size, bool dir) {
		int stride = GetStride(dir);
		int o_stride = GetStride(!dir);

		for (int i = 0; i < it_size; i++) {
			StackBlur1DFilter(src + i * o_stride, src + i * o_stride
				, filter_size, dir
#ifdef STACK_BLUR_ALPHA
				, (bBlurAlpha
					? alphaGetter
					: normalGetter)
				, (bBlurAlpha
					? alphaSetter
					: normalSetter));
#else
				, normalGetter, normalSetter);
#endif // STACK_BLUR_ALPHA
		}
	};

	auto multithread = [&](BYTE* buff, bool dir) {
		std::vector<std::thread> t_vec;

		int stride = GetStride(dir);
		int o_stride = GetStride(!dir);

		for (int i = 0; i < divide; i++) {
			//Edge
			int t_rsize = dir ? height : width;
			int t_risize = ((!dir) ? t_height : t_width);

			if (i == divide - 1) {
				t_risize = ((!dir) ? height : width) - i * t_risize;
			}

			int offset = i * ((!dir) ? t_height : t_width);
			//Filter1D(buff + offset * o_stride, t_risize, t_rsize, dir);
			t_vec.emplace_back(std::thread(Filter1D, buff + offset * o_stride, t_risize, t_rsize, dir));
		}

		for (auto& it : t_vec) {
			it.join();
		}
	};

	multithread(coef.pData, Dir_X);
	multithread(coef.pData, Dir_Y);

#ifdef STACK_BLUR_ALPHA
	if (img->HasAlpha() && !IsOpaque(img)) {
		bBlurAlpha = true;

		multithread(coef.pAlphaData, Dir_X);
		multithread(coef.pAlphaData, Dir_Y);
	}
#endif // STACK_BLUR_ALPHA

	ReleaseSfCoef(img, coef);

	//还原大小
	if (bScale) {
		pSrc->Clone(*img, owidth, oheight);
		delete img;
	}

	return;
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
