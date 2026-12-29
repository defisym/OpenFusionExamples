#pragma once

#include "SurfaceOps.h"
#include <algorithm>
#include <tuple>

// ------------------
// Perspection transformation
// ------------------

// use macro to speed up compiling
#ifdef PERSPECTIVE_TRANSFORMATION
#pragma warning(disable : 4819)

#include "Eigen/Dense"

inline void GetReversePerspectiveTransformationPoint(double in[3][3]){
	Eigen::Matrix<double, 3, 3, Eigen::RowMajor> arr(in[0]);
	arr = arr.inverse().eval();

	std::copy_n(arr.data(), 9, &in[0][0]);
}

inline constexpr auto PerspectiveTransformationPoint(const double x, const double y,
	const double matrix[3][3]) {
	const auto div = (matrix[2][0] * x + matrix[2][1] * y + matrix[2][2]);
	const auto newX = (matrix[0][0] * x + matrix[0][1] * y + matrix[0][2]) / div;
	const auto newY = (matrix[1][0] * x + matrix[1][1] * y + matrix[1][2]) / div;

	return std::make_tuple(newX, newY);
}

inline constexpr auto GetPerspectiveTransformationSize(const double width, const double height,
	const double matrix[3][3]) {
	const auto [xLT, yLT] = PerspectiveTransformationPoint(0, 0, matrix);
	const auto [xRT, yRT] = PerspectiveTransformationPoint(width, 0, matrix);
	const auto [xLB, yLB] = PerspectiveTransformationPoint(0, height, matrix);
	const auto [xRB, yRB] = PerspectiveTransformationPoint(width, height, matrix);

	const auto xList = { xLT, xRT, xLB, xRB };
	const auto yList = { yLT, yRT, yLB, yRB };

	//auto getOffset = [] (const auto& list) {
	//	auto min = (std::min)(list);
	//	auto max = (std::max)(list);

	//	return max - min;
	//};

	//const auto newWidth = getOffset(xList);
	//const auto newHeight = getOffset(yList);

	//return std::make_tuple(newWidth, newHeight);

	auto minX = (std::min)(xList);
	auto maxX = (std::max)(xList);
	auto minY = (std::min)(yList);
	auto maxY = (std::max)(yList);

	return std::make_tuple(minX, minY, maxX, maxY);
}

inline LPSURFACE PerspectiveTransformation(const LPSURFACE pSrc, const double matrix[3][3]) {
	const auto [minX, minY, maxX, maxY]
		= GetPerspectiveTransformationSize(pSrc->GetWidth(), pSrc->GetHeight(), matrix);

	const auto newWidth = static_cast<int>(maxX - minX);
	const auto newHeight = static_cast<int>(maxY - minY);

	const auto pBitmap = CreateSurface(FusionBitmapDepth, newWidth, newHeight);
	pBitmap->CreateAlpha();

	double rm[3][3] = { 0.0 };
	std::copy_n(&matrix[0][0], 9, &rm[0][0]);
	GetReversePerspectiveTransformationPoint(rm);

	const auto pSrcCoef = GetSfCoef(pSrc);
	if (pSrcCoef.pData == nullptr || pSrcCoef.pAlphaData == nullptr) {
		delete pBitmap;

		return nullptr;
	}

	const auto width = pSrc->GetWidth();
	const auto height = pSrc->GetHeight();

#ifdef OFE_BITMAP_RASTER
	{
		const auto dst = GetSfCoef(pBitmap);
		if (ofe::graphics::ProjectBitmap(BitmapView(pSrcCoef, width, height),
			BitmapView(dst, newWidth, newHeight), rm, static_cast<int>(minX), static_cast<int>(minY)))
			return pBitmap;
	}
#endif
	IteratePixel(pBitmap, [&] (const int x, const int y,
		const SfCoef& sfCoef,
		BYTE* pPixel, BYTE* pAlphaPixel) {
			//const auto r = static_cast<BYTE>(pPixel[2]);
			//const auto g = static_cast<BYTE>(pPixel[1]);
			//const auto b = static_cast<BYTE>(pPixel[0]);
			//const auto a = static_cast<BYTE>(pAlphaPixel[0]);

			const auto [nx, ny] = PerspectiveTransformationPoint(x + static_cast<int>(minX),
				y + static_cast<int>(minY),
				rm);
			const auto nxi = Range(static_cast<int>(nx), 0, width - 1);
			const auto nyi = Range(static_cast<int>(ny), 0, height - 1);

			const auto pSrcPixel = GetPixelAddress(width, height, nxi, nyi, pSrcCoef);
			const auto pSrcAlphaPixel = GetAlphaPixelAddress(width, height, nxi, nyi, pSrcCoef);

			pPixel[2] = pSrcPixel[2];
			pPixel[1] = pSrcPixel[1];
			pPixel[0] = pSrcPixel[0];

			pAlphaPixel[0] = pSrcAlphaPixel[0];
	});

	return pBitmap;
}
#endif
