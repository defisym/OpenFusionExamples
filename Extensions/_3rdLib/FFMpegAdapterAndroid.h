#pragma once

#ifdef __ANDROID__
#include "FFMpegAdapter.h"

// MediaCodec owns Surface buffers; the Java binding owns the Surface itself.
struct FFMpegAdapterAndroid final : FFMpegAdapter {
    explicit FFMpegAdapterAndroid(AVHWDeviceContext* device, void* borrowedSurface = nullptr)
        : FFMpegAdapter(device), surface(borrowedSurface) {}
private:
    void* surface;
public:
    const AVCodec* SelectDecoder(const AVCodec* codec) override;
    AVPixelFormat PixelFormat(const AVCodec* codec) override;
    bool OwnsDecoderContext() const override { return true; }
    int InitDecoder(AVCodecContext* context) override;
    void ReleaseDecoder(AVCodecContext* context) override;
    void convert_textureFrame(AVCodecContext* context, AVFrame* frame,
        const FrameDataCallBack& callback) override;
};
#endif
