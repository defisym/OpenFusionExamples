#pragma once

#ifdef __ANDROID__
#include "FFMpegAdapter.h"

// The JNI session keeps the borrowed Surface alive until both decoders close.
struct FFMpegDeviceAndroid final : FFMpegDevice {
    explicit FFMpegDeviceAndroid(void* surface) : surface(surface) {}
    bool Shareable() const override { return false; }
    const AVCodec* SelectDecoder(const AVCodec* codec, AVHWDeviceType type) const override;
    int Create(AVBufferRef** device, AVHWDeviceType type) const override;
    int ConfigureDecoder(AVCodecContext* context) const override;
private:
    void* surface;
};

struct FFMpegAdapterAndroid final : FFMpegAdapter {
    using FFMpegAdapter::FFMpegAdapter;
    void convert_textureFrame(AVCodecContext* context, AVFrame* frame,
        const FrameDataCallBack& callback) override;
};
#endif
