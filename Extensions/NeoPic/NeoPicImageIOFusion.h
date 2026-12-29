#pragma once

#include "NeoPicTextureFusion.h"

// All decoding and hardware promotion happen on the Fusion side. A hardware
// conversion must leave the old handle intact for other users and shaders.
namespace NeoPicImageIOFusion {
    inline NeoPicTextureHandle Promote(LPRDATA rdPtr, NeoPicTextureHandle image) {
        if (!image || image->IsHardware()) return image;
        auto surface = NeoPicTextureFusion::Native(image);
        if (!surface) return {};
        return NeoPicTextureFusion::Adopt(ConvertHWATexture(rdPtr, surface));
    }

    inline NeoPicTextureHandle Load(LPRDATA rdPtr, LPCWSTR path, LPCWSTR key, bool hardware) {
        std::unique_ptr<cSurface> bitmap(CreateSurface(FusionBitmapDepth, 4, 4));
        if (!bitmap) return {};
        bool loaded;
        if (StrEmpty(key)) {
            loaded = _LoadFromFile(bitmap.get(), path, rdPtr, -1, -1, true, rdPtr->stretchQuality);
        } else {
            Encryption encryption;
            encryption.GenerateKey(key);
            encryption.OpenFile(path);
            encryption.Decrypt();
            loaded = _LoadFromMemFile(bitmap.get(), encryption.GetOutputData(),
                encryption.GetOutputDataLength(), rdPtr, -1, -1, true, rdPtr->stretchQuality);
        }
        if (!loaded || !bitmap->IsValid()) return {};
        if (!_AddAlpha(bitmap.get())) return {};
        auto image = NeoPicTextureFusion::Adopt(std::move(bitmap));
        return hardware ? Promote(rdPtr, std::move(image)) : image;
    }

    inline NeoPicTextureHandle Clone(LPRDATA rdPtr, LPSURFACE source) {
        if (!source || !source->IsValid()) return {};
        // Clone inherits the source depth, even on a pre-created destination.
        // Normalize borrowed software images once before they enter the cache.
        if (!IsHWA(source) && source->GetDepth() != FusionBitmapDepth) {
            std::unique_ptr<cSurface> copy(CreateSurface(FusionBitmapDepth, source->GetWidth(), source->GetHeight()));
            if (!copy || !copy->IsValid()) return {};
            if (source->HasAlpha()) {
                copy->CreateAlpha();
                if (!copy->HasAlpha()) return {};
            }
            if (!source->Blit(*copy, 0, 0, BMODE_OPAQUE, BOP_COPY, 0,
                              source->HasAlpha() ? BLTF_COPYALPHA : 0)) return {};
            copy->SetTransparentColor(source->GetTransparentColor());
            return NeoPicTextureFusion::Adopt(std::move(copy));
        }
        return NeoPicTextureFusion::Adopt(CreateCloneSurface(rdPtr, source));
    }

    inline NeoPicTextureHandle EditableBitmap(LPRDATA rdPtr, LPSURFACE source) {
        if (!source || !source->IsValid()) return {};
        return IsHWA(source) ? NeoPicTextureFusion::Adopt(ConvertBitmap(source)) : Clone(rdPtr, source);
    }

    inline NeoPicTextureHandle Clone(LPRDATA rdPtr, const NeoPicTextureHandle& source) {
        return Clone(rdPtr, NeoPicTextureFusion::Native(source));
    }
}

inline bool ShaderRef::operator()(const NeoPicTexture& texture) const {
    if (IsDestroyed(pObject)) return false;
    const auto object = reinterpret_cast<LPRDATA>(pObject);
    const auto effect = EffectUtilities::GetEffect(object->rs.rsEffect, object->rs.rsEffectParam);
    if (!effect || effect != pEffect || effect->m_pFxBuf != m_pFxBuf) return false;
    const auto index = EffectUtilities::GetParamIndex(effect, paramName);
    if (index == -1 || effect->GetParamType(index) != EFFECTPARAM_SURFACE) return false;
    const auto surface = NeoPicTextureFusion::Native(texture);
    return surface && effect->GetParamSurfaceValue(index) == GetSurfaceImplementation(*surface);
}
