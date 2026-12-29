#pragma once

#include "SurfaceLock.h"
#include "../Graphics/Raster.h"

static_assert(FusionBitmapDepth == sizeof(std::uint32_t) * 8);

// Own the SDK locks, borrowing only the surface. The alpha plane runs in
// the opposite direction from the normalized color rows.
class FusionPixelView final : public ofe::graphics::PixelView {
	SfCoef lock;

public:
	explicit FusionPixelView(SfCoef&& acquired) noexcept : lock(std::move(acquired)) {
		auto* surface = lock.Surface();
		if (!surface || !lock.pData || lock.byte != 4 || lock.pitch % 4 ||
			reinterpret_cast<std::uintptr_t>(lock.pData) % alignof(std::uint32_t) ||
			(surface->HasAlpha() && !lock.pAlphaData)) return;
		const int height = surface->GetHeight();
		auto* alpha = lock.pAlphaData ? lock.pAlphaData + (height - 1) * lock.alphaPitch : nullptr;
		PixelView::operator=(Bgrx({reinterpret_cast<std::uint32_t*>(lock.pData), lock.pitch / 4},
			{alpha, -lock.alphaPitch}, {surface->GetWidth(), height}));
	}
	explicit FusionPixelView(LPSURFACE surface) : FusionPixelView(GetSfCoef(surface)) {}
	FusionPixelView(FusionPixelView&& other) noexcept : FusionPixelView(std::move(other.lock)) {
		other.Reset();
	}
	FusionPixelView& operator=(FusionPixelView&& other) noexcept {
		if (this != &other) {
			lock = std::move(other.lock);
			PixelView::operator=(std::move(other));
			other.Reset();
		}
		return *this;
	}
};
