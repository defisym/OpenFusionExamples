#pragma once

#include "SurfaceOps.h"
#include "ImageFlt.h"
#include "ImgFlt.h"
#include "CfcFile.h"
#include <map>
#include <climits>
#include <cstdlib>

inline void _SavetoClipBoard(LPSURFACE Src, bool release = false, HWND Handle = NULL);
inline void __SavetoClipBoard(LPSURFACE Src, HWND Handle = NULL, bool release = false);
inline void __SavetoFile(LPRDATA rdPtr, LPSURFACE Src, LPCWSTR FilePath, LPCWSTR DefaultFilterName = nullptr, bool release = false);

// ------------------------
// Filter
// ------------------------

//Get Ext's FilterName
struct LPWSTR_Compare
{
	bool operator()(LPCWSTR l, LPCWSTR r)  const noexcept { return (wcscmp(l, r) < 0); };
};

inline LPCWSTR GetFilterName(LPCWSTR Name, LPCWSTR DefaultFilterName = nullptr) {
	//To Lower
	auto LowerWStr = [](LPWSTR Str)->LPWSTR {
		int i = 0;
		while (Str[i]) {
			Str[i] = towlower(Str[i]);
			i++;
		}
		return Str;
	};

	//常量会被放入全局变量区
	const std::map<LPCWSTR, LPCWSTR, LPWSTR_Compare> ExtList{
		{_T(".png"),_T("Portable Network Graphics")},
		{_T(".tga"),_T("Targa Bitmap")},
		{_T(".bmp"),_T("Windows Bitmap")},
		{_T(".jpg"),_T("JPEG")},
		{_T(".flc"),_T("Autodesk FLIC")},
		{_T(".gif"),_T("Compuserve Bitmap")},
		{_T(".avi"),_T("Video For Windows")},
		{_T(".pcx"),_T("PaintBrush")}
	};

	WCHAR* Ext = new WCHAR[wcslen(Name) + 1];
	wcscpy_s(Ext, wcslen(Name) + 1, Name);
	LowerWStr(Ext);

	auto it = ExtList.find(Ext);
	delete[] Ext;

	//default format is JPEG
	//return _T("JPEG");
	return (it != ExtList.end()) ? it->second : ((DefaultFilterName == nullptr) ? _T("JPEG") : DefaultFilterName);
};

//Get Filter ID By Ext
inline DWORD GetFilterIDByExt(LPRDATA rdPtr, LPCTSTR Ext, LPCWSTR DefaultFilterName = nullptr) {
	//Surface
	CImageFilterMgr* pImgMgr = rdPtr->rHo.hoAdRunHeader->rh4.rh4Mv->mvImgFilterMgr;
	CImageFilter    pFilter(pImgMgr);

	auto GetFilterID = [pImgMgr](LPCWSTR Ext)->DWORD {
		for (int i = 0; i < pImgMgr->GetFilterCount(); i++) {
			auto Exts = pImgMgr->GetFilterExtsW(i);
			if (Exts == nullptr) {
				return 0;
			}

			for (size_t j = 0; Exts[j] != nullptr; j++) {
				if (_wcsicmp(Exts[j], Ext) == 0) {
					return pImgMgr->GetFilterID(i);
				}
			}
		}

		return 0;
	};

	auto Result = GetFilterID(Ext);

	return Result != 0 ? Result : GetFilterID(L"JPG");
}

//Get Filter ID By File Name
inline DWORD GetFilterIDByFileName(LPRDATA rdPtr, LPCTSTR FilePath, LPCWSTR DefaultFilterName = nullptr) {
	//Get Ext from FileName
	WCHAR* Ext = new WCHAR[FILENAME_MAX];
	_wsplitpath_s(FilePath, NULL, 0, NULL, 0, NULL, 0, Ext, FILENAME_MAX);

	//DWORD FilterID = GetFilterIDByExt(rdPtr, Ext);
	DWORD FilterID = GetFilterIDByExt(rdPtr, Ext + 1);

	delete[] Ext;

	return FilterID;
}

// ------------------------
// Save && Load
// ------------------------

//Save to Clipboard
inline void _SavetoClipBoard(LPSURFACE Src, bool release, HWND Handle) {
	if (!Src->IsValid()) {
		return;
	}

	OpenClipboard(Handle);
	EmptyClipboard();

	HGLOBAL cb = GlobalAlloc(GMEM_MOVEABLE, Src->GetDIBSize());

	if (cb == NULL) {
		return;
	}

	BITMAPINFO* OutPut = (BITMAPINFO*)GlobalLock(cb);

	Src->SaveImage(OutPut, (BYTE*)(OutPut + 1) - 4);
	SetClipboardData(CF_DIB, OutPut);

	GlobalUnlock(cb);
	CloseClipboard();

	if (release) {
		delete Src;
	}
}

inline void __SavetoClipBoard(LPSURFACE Src, HWND Handle, bool release) {
	_SavetoClipBoard(Src, release, Handle);
}

//Save to File
inline void _SavetoFile(LPSURFACE Src, LPCWSTR FilePath, LPRDATA rdPtr, bool release = false, LPCWSTR DefaultFilterName = nullptr) {
	if (Src == nullptr || !Src->IsValid()) {
		return;
	}

	BOOL result = FALSE;

	ProcessBitmap(rdPtr, Src, [&](const LPSURFACE pBitmap) {
		CImageFilterMgr* pImgMgr = rdPtr->rHo.hoAdRunHeader->rh4.rh4Mv->mvImgFilterMgr;
		result = ExportImage(pImgMgr, FilePath, pBitmap, GetFilterIDByFileName(rdPtr, FilePath, DefaultFilterName));
		});

	if (release) {
		delete Src;
	}
}

inline void __SavetoFile(LPRDATA rdPtr, LPSURFACE Src, LPCWSTR FilePath, LPCWSTR DefaultFilterName, bool release) {
	_SavetoFile(Src, FilePath, rdPtr, release, DefaultFilterName);
}

//Load From ClipBoard
inline void _LoadFromClipBoard(LPSURFACE Src, int width, int height, bool NoStretch, bool HighQuality, HWND Handle = NULL) {
	if (IsClipboardFormatAvailable(CF_DIB) && OpenClipboard(Handle)) {
		//BMP
		HANDLE handle = GetClipboardData(CF_DIB);
		BITMAPINFO* bmp = (BITMAPINFO*)GlobalLock(handle);

		if (bmp) {
			// Src is borrowed (it may even be NeoSurface::this). Recreate
			// its implementation in place so the caller keeps a valid pointer.
			const int w = bmp->bmiHeader.biWidth;
			const int h = bmp->bmiHeader.biHeight;
			if (w > 0 && h != 0 && h != LONG_MIN) {
				cSurface temp;
				auto* image = NoStretch ? Src : &temp;
				CreateSurface(image, FusionBitmapDepth, w, std::abs(h));
				if (image->LoadImage(bmp, GetDIBBitmap(bmp)) && !NoStretch) {
					CreateSurface(Src, FusionBitmapDepth, width, height);
					Stretch(image, Src, HighQuality);
				}
			}
			GlobalUnlock(handle);
		}
		CloseClipboard();
	}
}

// ------------------------
// Load from file
// ------------------------

// return false if created the blank surface
#ifdef _NO_REF
inline bool _LoadCore(LPRDATA rdPtr, const LPSURFACE Src,
	int width, int height, bool NoStretch, bool HighQuality,
	const std::function<bool(CImageFilterMgr*, const LPSURFACE)>& load) {
#else
inline bool _LoadCore(LPRDATA rdPtr, LPSURFACE& Src,
	int width, int height, bool NoStretch, bool HighQuality,
    const std::function<bool(CImageFilterMgr*, const LPSURFACE)>& load) {
#endif // _NO_REF
	//MGR
	CImageFilterMgr* pImgMgr = rdPtr->rHo.hoAdRunHeader->rh4.rh4Mv->mvImgFilterMgr;
	CImageFilter    pFilter(pImgMgr);

	bool ret = true;

	if (NoStretch) {
		if (!Src->IsValid() || Src->GetDepth() != FusionBitmapDepth)
			CreateSurface(Src, FusionBitmapDepth, 4, 4);
		if (!load(pImgMgr, Src)) {
			CreateBlankSurface(Src);
			ret = false;
		}
	}
	else {
		LPSURFACE pImg = CreateSurface(FusionBitmapDepth, 4, 4);

		if (load(pImgMgr, pImg)) {
#ifdef _NO_REF
			CreateSurface(Src, FusionBitmapDepth, width, height);
#else
			delete Src;
			Src = CreateSurface(FusionBitmapDepth, width, height);
#endif // _NO_REF
			if (pImg->HasAlpha()) Src->CreateAlpha();
			Stretch(pImg, Src, HighQuality);
		}
		else {
			CreateBlankSurface(Src);
			ret = false;
		}

		delete pImg;
	}

	return ret;
}

#ifdef _NO_REF
inline bool _LoadFromFile(const LPSURFACE Src, LPCTSTR FilePath,
    LPRDATA rdPtr, int width, int height, bool NoStretch, bool HighQuality) {
    return _LoadCore(rdPtr, Src,
        width, height, NoStretch, HighQuality,
        [FilePath] (CImageFilterMgr* pImgMgr, const LPSURFACE pSf) {
            return ImportImage(pImgMgr, FilePath, pSf, nullptr, IMPORT_IMAGE_USESURFACEDEPTH);
        });
}

inline bool _LoadFromMemFile(const LPSURFACE Src, LPBYTE pData, DWORD dataSz,
    LPRDATA rdPtr, int width, int height, bool NoStretch, bool HighQuality) {
	CInputMemFile MemFile;
	MemFile.Create(pData, dataSz);

    return _LoadCore(rdPtr, Src,
        width, height, NoStretch, HighQuality,
        [&MemFile] (CImageFilterMgr* pImgMgr, const LPSURFACE pSf) {
            return ImportImageFromInputFile(pImgMgr, &MemFile, pSf, nullptr, IMPORT_IMAGE_USESURFACEDEPTH);
        });
}
#else
inline bool _LoadFromFile(LPSURFACE& Src, LPCTSTR FilePath,
    LPRDATA rdPtr, int width, int height, bool NoStretch, bool HighQuality) {
    return _LoadCore(rdPtr, Src,
        width, height, NoStretch, HighQuality,
        [FilePath] (CImageFilterMgr* pImgMgr, LPSURFACE& pSf) {
            return ImportImage(pImgMgr, FilePath, pSf, nullptr, IMPORT_IMAGE_USESURFACEDEPTH);
        });
}

inline bool _LoadFromMemFile(LPSURFACE& Src, LPBYTE pData, DWORD dataSz,
    LPRDATA rdPtr, int width, int height, bool NoStretch, bool HighQuality) {
	CInputMemFile MemFile;
	MemFile.Create(pData, dataSz);

    return _LoadCore(rdPtr, Src,
        width, height, NoStretch, HighQuality,
        [&MemFile] (CImageFilterMgr* pImgMgr, LPSURFACE& pSf) {
            return ImportImageFromInputFile(pImgMgr, &MemFile, pSf, nullptr, IMPORT_IMAGE_USESURFACEDEPTH);
        });
}
#endif // _NO_REF
