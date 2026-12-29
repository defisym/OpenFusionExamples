#pragma once

#include "SurfaceLock.h"
#include "d3d11surfinfo.h"
#include "D3dSurfInfo.h"
#include <functional>
#include <memory>
#include <type_traits>
#include <cstdint>

inline bool IsHWA(LPSURFACE Src);
inline void ConvertToHWATexture(LPRDATA rdPtr, LPSURFACE& Src,
    int type = ST_HWA_ROMTEXTURE);

inline void ProcessBitmap(LPSURFACE pSf, const std::function<void(const LPSURFACE pBitmap)>& processor);

// ------------------------------------
// Surface
// ------------------------------------

// ------------------------
// Surface macro
// ------------------------

constexpr auto Dir_X = false;
constexpr auto Dir_Y = true;

constexpr auto Do_Normal = false;
constexpr auto Do_Alpha = true;

constexpr auto Fast = false;
constexpr auto HighQuality = true;

inline void FreeColMask(LPSMASK& pColMask) {
	if (pColMask != nullptr) {
		free(pColMask);
		pColMask = nullptr;
	}
}

// ------------------------
// Double buffer helper
// ------------------------

struct RenderHelper {
    LPSURFACE pSf = nullptr;

    RenderHelper(LPSURFACE p,
        BOOL bClear = TRUE, RGBAREF dwRgba = 0) :pSf(p) {
        if (!IsHWA(p)) { return; }
        pSf = p;
        pSf->BeginRendering(bClear, dwRgba);
    }
    ~RenderHelper() {
        if (pSf == nullptr) { return; }
        pSf->EndRendering();
    }
};

struct RenderTargetHelper {
    LPSURFACE pSf = nullptr;
    LPSURFACE pRTT = nullptr;

    RenderTargetHelper(LPSURFACE p) :pSf(p) {
        if (!IsHWA(p)) { return; }
        pSf = p;
        pRTT = pSf->GetRenderTargetSurface();
    }
    ~RenderTargetHelper() {
        if (pSf == nullptr) { return; }
        pSf->ReleaseRenderTargetSurface(pRTT);
    }

    LPSURFACE GetRenderTarget()const { return pRTT; }
};

// ------------------------------------
// Result:
// ST_HWA_SCREEN -> RenderHelper:
//                          both D3D11Texture/RenderTargetTexture are null
//               -> RenderTargetHelper:
//                          RenderTargetTexture
// ST_HWA_RTTEXTURE  -> RenderHelper:
//                          both D3D11Texture/RenderTargetTexture are not null
//                          D3D11Texture will crash
//                          only RenderTargetTexture is valid
//                   -> RenderTargetHelper:
//                          both D3D11Texture/RenderTargetTexture are null
// ST_HWA_ROUTEXTURE -> same as ST_HWA_ROMTEXTURE
// ST_HWA_ROMTEXTURE -> RenderHelper:
//                          both D3D11Texture/RenderTargetTexture are null
//                   -> RenderTargetHelper:
//                          both D3D11Texture/RenderTargetTexture are null
// ------------------------------------
//
//#include "../_3rdLib/D3DUtilities/TextureUtilities.h"
//
//auto RenderHelperTest = [] (LPSURFACE pSf) {
//    auto GetTextureDesc = [] (const D3D11SURFINFO& info) {
//        auto Texture = CastPointer((void**)info.m_ppD3D11Texture);
//        auto TextureDesc = GetDesc(Texture);
//        auto RTTTexture = CastPointer((void**)info.m_ppD3D11RenderTargetTexture);
//        auto RTTTextureDesc = GetDesc(RTTTexture);
//
//        return;
//        };
//
//    auto type = pSf->GetType();
//
//    {
//        auto helper = RenderHelper{ pSf };
//        GetTextureDesc(GetD3D11SurfaceInfo(pSf));
//
//    }
//    {
//        auto helper = RenderTargetHelper{ pSf };
//        GetTextureDesc(GetD3D11SurfaceInfo(helper.GetRenderTarget()));
//    }
//    };

// ------------------------
// Create surface
// ------------------------

inline LPSURFACE CreateHWASurface(int depth, int width, int height,
	int type = ST_HWA_ROMTEXTURE, int driver = SD_D3D11) {
	LPSURFACE proto = nullptr;
	GetSurfacePrototype(&proto, depth, type, driver);

	const auto hwa = new cSurface;
	hwa->Create(width, height, proto);

	return hwa;
}

inline void CreateHWASurface(LPSURFACE pSf,
    int depth, int width, int height,
    int type = ST_HWA_ROMTEXTURE, int driver = SD_D3D11) {
	LPSURFACE proto = nullptr;
	GetSurfacePrototype(&proto, depth, type, driver);

	pSf->Create(width, height, proto);
}

inline LPSURFACE CreateHWASurface(LPRDATA rdPtr,
    int depth, int width, int height,
	int type = ST_HWA_ROMTEXTURE) {
	LPSURFACE wSurf = WinGetSurface((int)rdPtr->rHo.hoAdRunHeader->rhIdEditWin);
	int sfDrv = wSurf->GetDriver();

	return CreateHWASurface(depth, width, height, type, sfDrv);
}

inline void CreateHWASurface(LPRDATA rdPtr, LPSURFACE pSf,
    int depth, int width, int height,
	int type = ST_HWA_ROMTEXTURE) {
	LPSURFACE wSurf = WinGetSurface((int)rdPtr->rHo.hoAdRunHeader->rhIdEditWin);
	int sfDrv = wSurf->GetDriver();

	CreateHWASurface(pSf, depth, width, height, type, sfDrv);
}

inline LPSURFACE CreateSurface(int depth, int width, int height) {
	LPSURFACE proto = nullptr;
	GetSurfacePrototype(&proto, depth, ST_MEMORYWITHDC, SD_DIB);

	const auto sur = new cSurface;
	sur->Create(width, height, proto);

	return sur;
}

inline void CreateSurface(LPSURFACE pSf, int depth, int width, int height) {
	LPSURFACE proto = nullptr;
	GetSurfacePrototype(&proto, depth, ST_MEMORYWITHDC, SD_DIB);

	pSf->Create(width, height, proto);
}

// failed to load, display blank
inline LPSURFACE CreateBlankSurface() {
	auto pSf = CreateSurface(FusionBitmapDepth, 4, 4);
	pSf->CreateAlpha();

	return pSf;
}

// failed to load, display blank
inline void CreateBlankSurface(LPSURFACE Src) {
	CreateSurface(Src, FusionBitmapDepth, 4, 4);
	Src->CreateAlpha();
}

[[deprecated ("Clone won't copy alpha of HWA surface")]]
inline LPSURFACE CreateCloneSurface(LPSURFACE Src) {
	const auto sur = new cSurface;
	sur->Clone(*Src);

	return sur;
}

inline LPSURFACE CreateCloneSurface(LPRDATA rdPtr, LPSURFACE pSrc) {
	// clone doesn't handle hwa alpha & rtt flip properly
	// so do it by hand
	if (IsHWA(pSrc) && pSrc->HasAlpha()) {
		auto pSf = CreateSurface(FusionBitmapDepth, pSrc->GetWidth(), pSrc->GetHeight());
		pSf->CreateAlpha();
		pSrc->Blit(*pSf);
		ConvertToHWATexture(rdPtr, pSf);

		return pSf;
	}
	else {
		const auto pSf = new cSurface;
		pSf->Clone(*pSrc);

		return pSf;
	}
}

// ------------------------
// Get info
// ------------------------

template<typename SurfInfo>
concept SurfInfoConcept = requires(SurfInfo info) {
    info.m_lSize;
    std::is_same_v<SurfInfo, D3DSURFINFO>
        || std::is_same_v<SurfInfo, D3D11SURFINFO>;
};

template<SurfInfoConcept SurfInfo>
inline SurfInfo GetSurfaceInfo(LPSURFACE pSf) {
    SurfInfo info = { };
	info.m_lSize= sizeof(SurfInfo);

	auto ret = pSf->GetDriverInfo(&info);

	return info;
}

inline auto GetD3DSurfaceInfo(LPSURFACE pSf) {
    return GetSurfaceInfo<D3DSURFINFO>(pSf);
}

inline auto GetD3D11SurfaceInfo(LPSURFACE pSf) {
    return GetSurfaceInfo<D3D11SURFINFO>(pSf);
}

inline auto GetD3DInfo(LPRDATA rdPtr) {
    auto pSf = WinGetSurface((int)rdPtr->rHo.hoAdRunHeader->rhIdEditWin);
    auto info = GetD3DSurfaceInfo(pSf);

    return info;
}

inline auto GetD3DDevice(LPRDATA rdPtr) {
    return GetD3DInfo(rdPtr).m_pD3DDevice;
}


inline auto GetD3D11Info(LPRDATA rdPtr) {
	auto pSf = WinGetSurface((int)rdPtr->rHo.hoAdRunHeader->rhIdEditWin);
	auto info = GetD3D11SurfaceInfo(pSf);

	return info;
}

inline auto GetD3D11Device(LPRDATA rdPtr) {
	return GetD3D11Info(rdPtr).m_pD3D11Device;
}

// ------------------------
// Transparent
// ------------------------

inline bool IsOpaque(LPSURFACE pSf) {
	if (!pSf || !pSf->IsValid()) return false;
	if (!pSf->HasAlpha()) return true;
	bool opaque = false;
	ProcessBitmap(pSf, [&](LPSURFACE bitmap) {
		const auto coef = GetSfAlphaCoef(bitmap);
		if (!coef.pAlphaData) return;
		for (int y = 0; y < bitmap->GetHeight(); ++y) {
			const auto* row = coef.pAlphaData + y * coef.alphaPitch;
			for (int x = 0; x < bitmap->GetWidth(); ++x)
				if (row[x] != 255) return;
		}
		opaque = true;
	});
	return opaque;
}

inline bool IsTransparent(LPSURFACE pSf) {
	bool result = false;

	if (!IsHWA(pSf)) {
		result = pSf->IsTransparent();
	}
	else {
		auto pTempMemSf = CreateSurface(FusionBitmapDepth
			, pSf->GetWidth(), pSf->GetHeight());

		pSf->Blit(*pTempMemSf);

		result = pTempMemSf->IsTransparent();

		delete pTempMemSf;
	}

	return result;
}

// not updated yet
constexpr BOOL transpTBD = -1;

inline BOOL GetTransparent(LPSURFACE pSf) {
	return IsHWA(pSf) ? transpTBD : pSf->IsTransparent();
}

// ------------------------
// Convert surface
// ------------------------

#define _NO_REF

#ifdef _NO_REF
#else
#endif // _NO_REF

// ------------------
// Convert to HWA
// ------------------

inline bool IsHWA(LPSURFACE Src) {
    return Src->GetType() >= ST_HWA_SCREEN;
}

inline LPSURFACE ConvertHWATarget(LPRDATA rdPtr, LPSURFACE Src) {
	return IsHWA(Src)
	? Src
	: CreateHWASurface(rdPtr,
        Src->GetDepth(), Src->GetWidth(), Src->GetHeight(),
        ST_HWA_RTTEXTURE);
}

inline void ConvertToHWATarget(LPRDATA rdPtr, LPSURFACE& Src) {
    if (IsHWA(Src)) { return; }

	auto pBitmap = Src;
	Src = ConvertHWATarget(rdPtr, Src);
	delete pBitmap;
}

inline LPSURFACE ConvertHWATexture(LPRDATA rdPtr, LPSURFACE Src,
    int type = ST_HWA_ROMTEXTURE) {
    if (IsHWA(Src)) { return Src; }

    cSurface* hwa = CreateHWASurface(rdPtr,
        Src->GetDepth(), Src->GetWidth(), Src->GetHeight(),
        type);

    if (Src->HasAlpha()) { hwa->CreateAlpha(); }
    Src->Blit(*hwa);

    return hwa;
}

inline void ConvertToHWATexture(LPRDATA rdPtr, LPSURFACE& Src, int type) {
    if (IsHWA(Src)) { return; }

    auto pBitmap = Src;
    Src = ConvertHWATexture(rdPtr, Src, type);
    delete pBitmap;
}

inline void ConvertToHWATexture_NRef(LPRDATA rdPtr, const LPSURFACE pOldSf,
    int type = ST_HWA_ROMTEXTURE) {
    if (IsHWA(pOldSf)) { return; }

    auto pHWA = ConvertHWATexture(rdPtr, pOldSf, type);
    CreateHWASurface(rdPtr,
        pOldSf, pOldSf->GetDepth(), pOldSf->GetWidth(), pOldSf->GetHeight(),
        type);

    pHWA->Blit(*pOldSf);

    delete pHWA;
}

// ------------------
// Convert to Bitmap
// ------------------

inline LPSURFACE ConvertBitmap(LPSURFACE pOldSf) {
	if (!pOldSf || !pOldSf->IsValid()) return nullptr;
	if (!IsHWA(pOldSf)) return pOldSf;
	std::unique_ptr<cSurface> bitmap(CreateSurface(FusionBitmapDepth, pOldSf->GetWidth(), pOldSf->GetHeight()));
	if (!bitmap || !bitmap->IsValid()) return nullptr;
	if (pOldSf->HasAlpha()) {
		bitmap->CreateAlpha();
		if (!bitmap->HasAlpha()) return nullptr;
	}
	if (!pOldSf->Blit(*bitmap)) return nullptr;
	return bitmap.release();
}

inline LPSURFACE ConvertBitmap(LPRDATA rdPtr, LPSURFACE pOldSf) {
	return ConvertBitmap(pOldSf);
}

inline void ConvertToBitmap(LPRDATA rdPtr, LPSURFACE& pOldSf) {
    if (!IsHWA(pOldSf)) { return; }

	auto pHWA = pOldSf;
	auto* converted = ConvertBitmap(rdPtr, pOldSf);
	if (!converted) return;
	pOldSf = converted;
	delete pHWA;
}

inline void ConvertToBitmap_NRef(LPRDATA rdPtr, const LPSURFACE pOldSf) {
    if (!IsHWA(pOldSf)) { return; }

	auto pBitmap = ConvertBitmap(rdPtr, pOldSf);
	if (!pBitmap) return;
	CreateSurface(pOldSf, FusionBitmapDepth, pOldSf->GetWidth(), pOldSf->GetHeight());

	pBitmap->Blit(*pOldSf);

	delete pBitmap;
}

// ------------------------
// Surface operation
// ------------------------

inline DWORD GetFlag(LPSURFACE Src, bool HighQuality) {
	DWORD flag = 0;

	if (HighQuality) {
		flag = flag | STRF_RESAMPLE;
	}
	if (Src->HasAlpha()) {
		flag = flag | STRF_COPYALPHA;
	}

	return flag;
}

inline void Stretch(LPSURFACE Src, LPSURFACE Des, bool HighQuality) {
	auto ret = Src->Stretch(*Des, 0, 0, Des->GetWidth(), Des->GetHeight(), BMODE_OPAQUE, BOP_COPY, 0, GetFlag(Src, HighQuality));

	return;
}

inline bool Offset(LPSURFACE Src, LPSURFACE Des,
	int X, int Y, bool Wrap = true) {
	if (X == 0 && Y == 0) {
		return false;
	}

	const auto bHWA = IsHWA(Src);

	if (bHWA) {
		Des->BeginRendering(TRUE, 0);
	}

	POINT hotSpot = { 0,0 };

	const auto width = Src->GetWidth();
	const auto height = Src->GetHeight();

	auto BlitBitmap = [&] (int x, int y) {
		//Src->Blit(*Des, x, y, BMODE_OPAQUE, BOP_COPY, 0, GetFlag(Src, HighQuality));
		Src->Blit(*Des, x, y, BMODE_TRANSP, BOP_COPY);
	};

	auto BlitHWA = [&] (int x, int y) {
		Src->BlitEx(*Des, (float)x, (float)y,
		1.0, 1.0, 0, 0,
		width, height, &hotSpot, (float)0,
		BMODE_TRANSP,
		BOP_COPY,0, STRF_RESAMPLE | STRF_COPYALPHA);
	};

	std::function<void(int, int)> Blit = nullptr;

	if (bHWA) {
		Blit = BlitHWA;
	}
	else {
		Blit = BlitBitmap;
	}

	Blit(X, Y);

	if (Wrap) {
		const int XWrap = X > 0 ? X - width : X + width;
		const int YWrap = Y > 0 ? Y - height : Y + height;

		Blit(X, YWrap);
		Blit(XWrap, Y);
		Blit(XWrap, YWrap);
	}

	if (bHWA) {
		Des->EndRendering();
	}

	return true;
}

// ------------------------
// Alpha
// ------------------------

// set alpha to coef
// 0 is transparent, 255 is opaque
inline bool _ForceAddAlpha(LPSURFACE Src, BYTE coef = 255) {
    if (!Src || !Src->IsValid()) return false;
    if (!Src->HasAlpha()) { Src->CreateAlpha(); }
    const auto sfCoef = GetSfAlphaCoef(Src);
    if (!sfCoef.pAlphaData) return false;
    memset(sfCoef.pAlphaData, coef, sfCoef.alphaSz);
    return true;
}

// add alpha then init to coef if surface doesn't have alpha channel
// 0 is transparent, 255 is opaque
inline bool _AddAlpha(LPSURFACE Src, BYTE coef = 255) {
    return Src && Src->IsValid() && (Src->HasAlpha() || _ForceAddAlpha(Src, coef));
}

// ------------------------
// Process
// ------------------------

// ------------------
// Process Bitmap
// ------------------

// create a temp bitmap pSf if needed
// don't use the bitmap in callback out of this function
inline void ProcessBitmap(LPSURFACE pSf, const std::function<void(const LPSURFACE pBitmap)>& processor) {
	if (!pSf || !pSf->IsValid()) return;
	if (!IsHWA(pSf)) return processor(pSf);
	std::unique_ptr<cSurface> bitmap(ConvertBitmap(pSf));
	if (bitmap && bitmap->IsValid()) processor(bitmap.get());
}

inline void ProcessBitmap(LPRDATA rdPtr, LPSURFACE pSf, const std::function<void(const LPSURFACE pBitmap)>& processor) {
	ProcessBitmap(pSf, processor);
}

// ------------------
// Process HWA
// ------------------

// create a temp HWA pSf if needed
inline void ProcessHWA(LPRDATA rdPtr, LPSURFACE pSf, const std::function<void(const LPSURFACE pHWA)>& processor) {
	auto bHWA = IsHWA(pSf);
	auto pHWA = pSf;

	if (!bHWA) {
		pHWA = ConvertHWATexture(rdPtr, pSf);
	}

	processor(pHWA);

	if (!bHWA) {
		delete pHWA;
	}
}

inline void ProcessPixel(LPSURFACE pSf, const std::function<void(const SfCoef& coef)>& processor) {
	ProcessBitmap(pSf, [&](const LPSURFACE Bitmap) {
		const auto coef = GetSfCoef(Bitmap);
		if (coef.pData == nullptr) {
			return;
		}

		if(Bitmap->HasAlpha() && coef.pAlphaData == nullptr) {
			return;
		}

		processor(coef);
	});
}

inline void ProcessPixel(LPRDATA rdPtr, LPSURFACE pSf, const std::function<void(const SfCoef& coef)>& processor) {
	ProcessPixel(pSf, processor);
}

inline void IteratePixel(LPSURFACE pSf, const std::function<void(int,int,const SfCoef&,BYTE*,BYTE*)>& process) {
	ProcessPixel(pSf, [&] (const SfCoef& coef) {
		//Dimensions
		int width = pSf->GetWidth();
		int height = pSf->GetHeight();

		//Lock buffer, get pitch etc.
		BYTE* pData = coef.pData;
		int pitch = coef.pitch;
		int size = coef.sz;
		int byte = coef.byte;

		//Alpha
		BYTE* pAlphaData = coef.pAlphaData;
		int alphaPitch = coef.alphaPitch;
		int alphaSz = coef.alphaSz;
		int alphaByte = coef.alphaByte;

		//Loop through all pixels
		for (int y = 0; y < height; ++y) {
			const auto yOffset = y * pitch;
			const auto yAlphaOffset =  (height - 1 - y) * alphaPitch;

			for (int x = 0; x < width; ++x) {
				const auto offset = yOffset + x * byte;
				BYTE* srcPixel = pData + offset;

				const auto alphaOffset = yAlphaOffset + x * alphaByte;
				BYTE* alphaPixel = pAlphaData ? pAlphaData + alphaOffset : nullptr;

				process(x, y, coef
					, srcPixel, alphaPixel);
			}
		}
});
}

inline uint64_t GetEstimateSize(LPSURFACE pSf) {
	return static_cast<uint64_t>(pSf->GetWidth()) * pSf->GetHeight()
		// depth -> byte
		* (static_cast<uint64_t>(pSf->GetDepth()) >> 3);
}

inline uint64_t GetEstimateSizeMB(LPSURFACE pSf) {
	return GetEstimateSize(pSf) >> 20;
}
