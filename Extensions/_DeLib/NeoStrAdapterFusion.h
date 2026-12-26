#pragma once

#include "NeoStrAdapter.h"
#include "NeoStrDefinitionGDIPlus.h"
#include <cstddef>
#include "UnicodeConversion.h"
#include <map>
#include <tuple>
#include <functional>
#include <cstring>
#include "NeoStrDefinitions.h"
#include <memory>
#include <ranges>
#ifdef NEOSTR_HARFBUZZ_GPU
#include <optional>
#include "NeoStrD3D11Frame.h"
#endif

// All access to GDI+ pixel storage and Fusion surfaces stays on the Windows side.
class NeoStrAdapterFusion final : public NeoStrAdapter, public NeoStrFrameSink<Bitmap>
#ifdef NEOSTR_HARFBUZZ_GPU
    , public NeoStrFrameSink<NeoStrD3D11Frame>
#endif
{
public:
    using ControlParams = std::vector<std::wstring_view>;
    using IConLib = std::map<DWORD, LPSURFACE>;
    using IConParamParser = std::function<DWORD(ControlParams&, IConLib&)>;

    struct IConData {
        IConLib* pIConLib = nullptr;
        LPRO pCaller = nullptr;
        LPRO pIConObject = nullptr;
        LPSURFACE pDefaultICon = nullptr;
        IConParamParser iconParamParser = nullptr;

        using ResizeCacheKey = std::tuple<LPSURFACE, int, bool, bool>;
        std::map<ResizeCacheKey, LPSURFACE> resizeCache;

        IConData() {
            pIConLib = new IConLib;
        }

        ~IConData() {
            ReleaseIConLib();

            delete pIConLib;
            pIConLib = nullptr;

            delete pDefaultICon;
            pDefaultICon = nullptr;
        }

        inline void ResetCaller() {
            this->pCaller = nullptr;

            this->pIConObject = nullptr;
            this->iconParamParser = nullptr;
        }

        inline bool CheckCallerValidity() {
            if (this->pCaller == nullptr || IsDestroyed((LPRO)this->pCaller)) {
                this->ResetCaller();

                return false;
            }

            return true;
        }

        // linked object changed, need to reset lib
        inline bool NeedUpdateICon(const LPRO pObject) const {
            return pIConObject != pObject;
        }

        // link to active -> pObject == LPRO
        // link to other object -> pObject == Callback Identifier
        // pIConObject == nullptr -> No ICon
        inline void UpdateICon(const LPRO pObject, const IConParamParser& parser) {
            if (NeedUpdateICon(pObject)) {
                ReleaseIConLib();
            }

            // always update callback, make sure the caller is valid
            this->pIConObject = pObject;
            this->iconParamParser = parser;
        }

        inline void ReleaseIConLib() {
            for (const auto& pIConSf : *this->pIConLib | std::views::values) {
                delete pIConSf;
            }

            this->pIConLib->clear();

            for (const auto& pIConResizeSf : this->resizeCache | std::views::values) {
                delete pIConResizeSf;
            }

            this->resizeCache.clear();
        }

        inline LPSURFACE GetDefaultICon() {
            if (this->pDefaultICon != nullptr) {
                return this->pDefaultICon;
            }

            LPSURFACE proto = nullptr;
            GetSurfacePrototype(&proto, 24, ST_MEMORYWITHDC, SD_DIB);

            this->pDefaultICon = new cSurface;
            this->pDefaultICon->Create(128, 128, proto);

            _AddAlpha(this->pDefaultICon, 175);

            this->pDefaultICon->Fill(RGB(200, 200, 200));

            this->pDefaultICon->Line(0, 0, 127, 0);
            this->pDefaultICon->Line(0, 0, 0, 127);
            this->pDefaultICon->Line(127, 127, 127, 0);
            this->pDefaultICon->Line(127, 127, 0, 127);

            this->pDefaultICon->Line(0, 0, 127, 127);
            this->pDefaultICon->Line(127, 0, 0, 127);

#ifdef _DEBUG
            //_SavetoClipBoard(this->pDefaultICon, false);
#endif // _DEBUG

            return this->pDefaultICon;
        }

        inline LPSURFACE GetICon(DWORD hImage) {
            auto bFound = hImage != FORMAT_INVALID_ICON;

            if (bFound) {
                const auto IConLibIt = pIConLib->find(hImage);
                return IConLibIt == pIConLib->end() ? GetDefaultICon() : IConLibIt->second;
            }
            else {
                return GetDefaultICon();
            }
        }
    };

private:
    std::unique_ptr<IConData> ownedIcons;
    IConData* icons;
    std::unique_ptr<cSurface> memory;
    std::unique_ptr<cSurface> hardware;
#ifdef NEOSTR_HARFBUZZ_GPU
    std::optional<RenderHelper> pass;
    void* device = nullptr;
#endif
    bool direct = false;
    enum class FrameState { Empty, Staged, Uploaded };
    FrameState state = FrameState::Empty;
    int hotSpotX = 0;
    int hotSpotY = 0;

    float xScale = 1.0;
    float yScale = 1.0;

    float angle = 0;

    int hwaDriver = 0;
    bool preMulAlpha = false;


public:
    explicit NeoStrAdapterFusion(IConData* shared = nullptr)
        : ownedIcons(shared ? nullptr : std::make_unique<IConData>()),
          icons(shared ? shared : ownedIcons.get()) {}

    IConData* Icons() const { return icons; }

    void LinkObject(LPRO object, const IConParamParser& parser) {
        if (ownedIcons) icons->UpdateICon(object, parser);
    }

    std::uint32_t ResolveIcon(NeoStrAdapter::ControlParams& params) override {
        if (!icons->pIConObject || !icons->iconParamParser) return FORMAT_INVALID_ICON;
        std::vector<std::wstring> storage;
        storage.reserve(params.size());
        ControlParams native;
        native.reserve(params.size());
        for (auto param : params) native.emplace_back(storage.emplace_back(utf32_to_wide(param)));
        return icons->iconParamParser(native, *icons->pIConLib);
    }

    inline void SetHWA(const int driver, const bool preMulAlpha) {
        this->hwaDriver = driver;
        this->preMulAlpha = preMulAlpha;
    }

    inline void SetHotSpot(const int hotSpotX = 0, const int hotSpotY = 0) {
        this->hotSpotX = hotSpotX;
        this->hotSpotY = hotSpotY;
    }

    inline void SetScale(const float xScale = 1.0, const float yScale = 1.0) {
        this->xScale = xScale;
        this->yScale = yScale;
    }

    inline void SetAngle(const float angle = 0) {
        this->angle = angle;
    }


#ifdef NEOSTR_HARFBUZZ_GPU
    bool EnableDirect(cSurface* screen) {
        const auto previous = device;
        device = nullptr;
        if (!preMulAlpha || hwaDriver != SD_D3D11 || !screen || !screen->IsValid()
            || screen->GetDriver() != SD_D3D11 || screen->GetType() != ST_HWA_SCREEN) return false;
        const auto info = GetD3D11SurfaceInfo(screen);
        if (!info.m_pD3D11Device || !info.m_pD3D11Context) return false;
        device = info.m_pD3D11Device;
        if (direct && previous != device) {
            state = FrameState::Empty;
            hardware.reset();
            direct = false;
        }
        return true;
    }

    bool Submit(NeoStrD3D11Frame& frame) override {
        if (!device) return false;
        state = FrameState::Empty;
        if (!direct || !hardware || hardware->GetWidth() != frame.width || hardware->GetHeight() != frame.height) {
            LPSURFACE proto = nullptr;
            if (!GetSurfacePrototype(&proto, 32, ST_HWA_RTTEXTURE, SD_D3D11) || !proto) return false;
            auto surface = std::make_unique<cSurface>();
            surface->Create(frame.width, frame.height, proto);
            if (!surface->IsValid()) return false;
            surface->CreateAlpha();
            hardware = std::move(surface);
            direct = true;
        }
        // An RTT exposes its render target view inside BeginRendering.
        // Its texture field and the screen's render-target proxy are not interchangeable.
        pass.emplace(hardware.get());
        const auto info = GetD3D11SurfaceInfo(hardware.get());
        auto** view = static_cast<ID3D11RenderTargetView**>(info.m_ppD3D11RenderTargetView);
        if (info.m_pD3D11Device != device || !view || !frame.Render(static_cast<ID3D11Device*>(info.m_pD3D11Device),
            static_cast<ID3D11DeviceContext*>(info.m_pD3D11Context), *view)) {
            pass.reset();
            return false;
        }
        memory.reset();
        state = FrameState::Staged;
        return true;
    }
#endif

    // The staging surface remains owned by this adapter until the next submission.
    cSurface* StagingSurface() const { return memory.get(); }

    bool Submit(Bitmap& bitmap) override {
        if (direct) {
#ifdef NEOSTR_HARFBUZZ_GPU
            pass.reset();
#endif
            hardware.reset();
            direct = false;
        }
        state = FrameState::Empty;
        const int w = static_cast<int>(bitmap.GetWidth());
        const int h = static_cast<int>(bitmap.GetHeight());
        if (w <= 0 || h <= 0 || w > D3D11_TEXTURE_SIZE || h > D3D11_TEXTURE_SIZE) return false;

        const Gdiplus::Rect bounds(0, 0, w, h);
        BitmapData data{};
        if (bitmap.LockBits(&bounds, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB,
            &data) != Gdiplus::Ok) return false;
        struct Unlock {
            Bitmap& bitmap;
            BitmapData& data;
            ~Unlock() { bitmap.UnlockBits(&data); }
        } unlock{bitmap, data};

        const auto* pixels = static_cast<const std::uint8_t*>(data.Scan0);
        const std::ptrdiff_t stride = data.Stride;
        const int bytes = w * 4;
        if (!pixels || (stride > -bytes && stride < bytes)) return false;
        if (!memory || memory->GetWidth() != w || memory->GetHeight() != h) {
            memory.reset(CreateSurface(32, w, h));
            if (!memory || !memory->IsValid()) {
                memory.reset();
                return false;
            }
            memory->CreateAlpha();
            hardware.reset();
        }
        auto surface = GetSfCoef(memory.get());
        if (!surface.pData || !surface.pAlphaData || surface.pitch < bytes ||
            surface.alphaByte <= 0 || surface.alphaPitch < w * surface.alphaByte) return false;

        // Fusion DIB color rows are bottom-up. Its separate alpha plane
        // is top-down, like the logical rows in the submitted frame.
        for (int y = 0; y < h; ++y) {
            const auto* row = pixels + y * stride;
            auto* dst = surface.pData + (h - 1 - y) * surface.pitch;
            std::memcpy(dst, row, bytes);
            auto* alpha = surface.pAlphaData + y * surface.alphaPitch;
            for (int x = 0; x < w; ++x) alpha[x * surface.alphaByte] = row[x * 4 + 3];
        }
        state = FrameState::Staged;
        return true;
    }

    void DrawIcon(std::uint32_t id, int x, int y, int size, bool resample) override {
        if (size <= 0 || size > D3D11_TEXTURE_SIZE) return;
        const auto src = icons->GetICon(id);
        if (!src) return;
        const auto key = IConData::ResizeCacheKey{src, size, resample, direct};
        auto& scaled = icons->resizeCache[key];
        if (!scaled) {
            scaled = CreateSurface(32, size, size);
            if (!scaled) return;
            scaled->CreateAlpha();
            const auto flags = resample ? STRF_RESAMPLE | STRF_RESAMPLE_TRANSP : 0;
            src->Stretch(*scaled, flags | STRF_COPYALPHA);
            if (direct) scaled->PremultiplyAlpha();
        }
#ifdef NEOSTR_HARFBUZZ_GPU
        if (direct) {
            scaled->Blit(*hardware, x, y, BMODE_TRANSP, BOP_COPY, 0, resample ? BLTF_ANTIA : 0);
            return;
        }
#endif
        scaled->Blit(*memory, x, y, BMODE_TRANSP, BOP_COPY, 0, resample ? BLTF_ANTIA : 0);
        MixAlpha(scaled, memory.get(), x, y);
    }

    void Finish() override {
#ifdef NEOSTR_HARFBUZZ_GPU
        if (direct) {
            pass.reset();
            state = FrameState::Uploaded;
            return;
        }
#endif
        if (preMulAlpha) memory->PremultiplyAlpha();
#if defined(REUSE_HWA) || defined(USE_RTT)
        if (!hardware)
#endif
        {
#ifdef USE_RTT
            hardware.reset(CreateHWASurface(32, memory->GetWidth(), memory->GetHeight(),
                ST_HWA_RTTEXTURE, hwaDriver));
            if (hardware) hardware->CreateAlpha();
#else
            hardware.reset(CreateHWASurface(32, memory->GetWidth(), memory->GetHeight(),
                ST_HWA_ROMTEXTURE, hwaDriver));
#endif
        }
        if (!hardware || !hardware->IsValid()) return;
#ifdef USE_RTT
        hardware->BeginRendering(TRUE, 0);
        memory->Blit(*hardware, 0, 0, BMODE_TRANSP);
        hardware->EndRendering();
#else
        memory->Blit(*hardware);
#endif
        state = FrameState::Uploaded;
    }

    struct BlitOptions {
        // ------------
        // scroll
        // ------------
        bool bScroll = false;

        float scrollCoefX = 0.0f;
        float scrollCoefY = 0.0f;

        int scrollOffsetX = 0;
        int scrollOffsetY = 0;

        // ------------
        // fusion params
        // ------------
        bool bNoBlit = false;

        BlitMode bm = BMODE_TRANSP;
        BlitOp bo = BOP_COPY;
        LPARAM boParam = 0;
        int bAntiA = 0;
    };

    // pRc: object rect
    inline void BlitResult(const LPSURFACE pDst,
        const LPRECT pRc,
        BlitOptions& opt, int borderOffsetX, int borderOffsetY, long layoutY) const {
        // Coordinate queries only need the staged dimensions. Actual blits
        // must wait for Finish, even if an older hardware surface still exists.
        if (state == FrameState::Empty) return;
        if (!opt.bNoBlit && (!pDst || state != FrameState::Uploaded)) return;

        auto* source = direct ? hardware.get() : memory.get();
        if (!opt.bScroll) {
            const auto pSf = opt.bNoBlit ? source : hardware.get();

            const int xOffset = -borderOffsetX;
            const int yOffset = -borderOffsetY + layoutY;

            POINT hotSpot = { this->hotSpotX - xOffset, this->hotSpotY - yOffset };

            const float xPos = static_cast<float>(pRc->left + this->hotSpotX);
            const float yPos = static_cast<float>(pRc->top + this->hotSpotY);

            if (!opt.bNoBlit) {
                const auto bRet = pSf->BlitEx(*pDst, xPos, yPos,
                    this->xScale, this->yScale,
                    0, 0, pSf->GetWidth(), pSf->GetHeight(),
                    &hotSpot, this->angle,
                    opt.bm, opt.bo, opt.boParam, opt.bAntiA);
            }

            // update coef based on display
            opt.scrollCoefX = 0.0f;
            opt.scrollCoefY = -1.0f * layoutY / pSf->GetHeight();
        }
        else {
            const auto pSf = source;

            auto sourceX = static_cast<int>(pSf->GetWidth() * opt.scrollCoefX) + borderOffsetX;
            auto sourceY = static_cast<int>(pSf->GetHeight() * opt.scrollCoefY) + borderOffsetY;
            auto objectWidth = (std::min)(pRc->right - pRc->left, static_cast<long>(pSf->GetWidth() - sourceX));
            auto objectHeight = (std::min)(pRc->bottom - pRc->top, static_cast<long>(pSf->GetHeight() - sourceY));

            if (sourceX >= pSf->GetWidth()) { return; }
            if (sourceY >= pSf->GetHeight()) { return; }

            // The hotspot stays relative to the source.
            POINT hotSpot = { this->hotSpotX, this->hotSpotY };

            float xPos = static_cast<float>(pRc->left + this->hotSpotX);
            float yPos = static_cast<float>(pRc->top + this->hotSpotY);

            if (sourceX < 0) { xPos -= sourceX; objectWidth += sourceX; sourceX = 0; }
            if (sourceY < 0) { yPos -= sourceY; objectHeight += sourceY; sourceY = 0; }

            if (objectWidth <= 0) { return; }
            if (objectHeight <= 0) { return; }

            if (!opt.bNoBlit) {
                // Bitmap uploads still crop from the DIB to preserve alpha.
                const auto bRet = pSf->BlitEx(*pDst, xPos, yPos,
                    this->xScale, this->yScale,
                    sourceX, sourceY, objectWidth, objectHeight,
                    &hotSpot, this->angle,
                    opt.bm, opt.bo, opt.boParam, opt.bAntiA);
            }

            // Character Y already includes layoutY. Undo it once along with the crop.
            opt.scrollOffsetX = sourceX - borderOffsetX;
            opt.scrollOffsetY = sourceY - borderOffsetY + layoutY;
        }
    }
};
