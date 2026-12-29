#pragma once

#ifdef PERSPECTIVE_TRANSFORMATION
#include "SurfaceOps.h"
#include "FusionPixelView.h"
#include "../Graphics/Projection.h"

inline std::unique_ptr<cSurface> PerspectiveTransformation(LPSURFACE source,
	const ofe::graphics::Projection& projection) {
	const auto [width, height] = projection.size;
	std::unique_ptr<cSurface> result(CreateSurface(FusionBitmapDepth, width, height));
	if (!result || !result->IsValid()) return {};
	result->CreateAlpha();
	FusionPixelView input(source), output(result.get());
	if (!ofe::graphics::Raster::Project(input, output, projection.inverse,
		projection.left, projection.top)) return {};
	return result;
}
#endif
