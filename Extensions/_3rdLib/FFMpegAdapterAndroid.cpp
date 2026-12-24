#include "FFMpegAdapterAndroid.h"

#ifdef __ANDROID__
#include <cstring>
#include <stdexcept>
extern "C" {
#include <libavcodec/mediacodec.h>
#include <libavutil/hwcontext_mediacodec.h>
#include <libavutil/opt.h>
}

const AVCodec* FFMpegDeviceAndroid::SelectDecoder(const AVCodec* codec, AVHWDeviceType type) const {
    if (type != AV_HWDEVICE_TYPE_MEDIACODEC) return codec;

    void* it = nullptr;
    while (const auto* decoder = av_codec_iterate(&it)) {
        if (decoder->id != codec->id || !av_codec_is_decoder(decoder)) continue;
        if (decoder->wrapper_name && std::strcmp(decoder->wrapper_name, "mediacodec") == 0)
            return decoder;
    }
    return codec;
}

int FFMpegDeviceAndroid::Create(AVBufferRef** device, AVHWDeviceType type) const {
    if (type != AV_HWDEVICE_TYPE_MEDIACODEC) return FFMpegDevice::Create(device, type);
    if (!surface) return AVERROR(EINVAL);

    auto* ref = av_hwdevice_ctx_alloc(type);
    if (!ref) return AVERROR(ENOMEM);

    auto* ctx = reinterpret_cast<AVHWDeviceContext*>(ref->data);
    static_cast<AVMediaCodecDeviceContext*>(ctx->hwctx)->surface = surface;
    const int ret = av_hwdevice_ctx_init(ref);
    if (ret < 0) {
        av_buffer_unref(&ref);
        return ret;
    }

    *device = ref;
    return 0;
}

int FFMpegDeviceAndroid::ConfigureDecoder(AVCodecContext* context) const {
    auto* device = reinterpret_cast<AVHWDeviceContext*>(context->hw_device_ctx->data);
    if (device->type != AV_HWDEVICE_TYPE_MEDIACODEC) return 0;
    return av_opt_set_int(context->priv_data, "ndk_codec", 1, 0);
}

void FFMpegAdapterAndroid::convert_textureFrame(AVCodecContext*, AVFrame* frame,
    const FrameDataCallBack& callback) {
    auto buffer = reinterpret_cast<AVMediaCodecBuffer*>(frame->data[3]);
    if (!buffer || av_mediacodec_release_buffer(buffer, 1) < 0)
        throw std::runtime_error("Cannot render MediaCodec Surface buffer");
    // No CPU pointer exists for a Surface frame. Signal presentation to the binding.
    callback(nullptr, frame->width, frame->height);
}
#endif
