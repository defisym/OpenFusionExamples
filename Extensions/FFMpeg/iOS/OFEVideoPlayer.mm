#import "OFEVideoPlayer.h"
#import <AVFAudio/AVFAudio.h>
#include "FFMpegPlayback.h"
#include "Encryption/KeyGen.h"

@implementation OFEVideoOptions
- (instancetype)init {
    if ((self = [super init])) {
        _accurate = _waitForFirstFrame = YES;
        _videoCodec = _audioCodec = @"";
    }
    return self;
}
@end

namespace {
struct Session {
    // A memory-backed FFMpeg borrows these bytes until after its destructor runs.
    NSData *source;
    std::unique_ptr<FFMpegPlayback> core;
    std::atomic_bool audioFailed{false};
};
void errorOut(NSError **out, NSString *message) {
    if (out) *out = [NSError errorWithDomain:@"OFE.FFMpeg" code:1
        userInfo:@{NSLocalizedDescriptionKey: message ?: @"FFmpeg failed"}];
}
}

@implementation OFEVideoPlayer {
    std::shared_ptr<Session> _session;
    NSString *_path;
    NSData *_data;
    FFMpegOptions _options;
    BOOL _accurate, _wait, _playing;
    int64_t _start;
    AVAudioEngine *_engine;
    float _tempo;
    int _volume, _frameWidth, _frameHeight;
}

+ (NSData *)decryptData:(NSData *)data password:(NSString *)password error:(NSError **)error {
    if (!password.length) return data;
    try {
        std::u16string text(password.length, 0);
        [password getCharacters:reinterpret_cast<unichar *>(text.data()) range:NSMakeRange(0, password.length)];
        auto bytes = encryption::transform_buffer(encryption::keygen::from_utf16(text), encryption::Mode::decrypt,
                                                  static_cast<const uint8_t *>(data.bytes), data.length);
        return [NSData dataWithBytes:bytes.data() length:bytes.size()];
    } catch (const std::exception& ex) { errorOut(error, @(ex.what())); return nil; }
}

- (instancetype)initWithPath:(NSString *)path data:(NSData *)data options:(OFEVideoOptions *)options
                   position:(int64_t)ms error:(NSError **)error {
    if (!(self = [super init])) return nil;
    _path = [path copy];
    _data = [data copy];
    _start = ms;
    _accurate = options.accurate;
    _wait = options.waitForFirstFrame;
    _volume = 100;
    _tempo = 1;
    _options.outputFormat = AV_PIX_FMT_RGBA;
    _options.SetThreadCount(std::clamp(options.threads, 0, 16));
    _options.videoCodecName = options.videoCodec.UTF8String ?: "";
    _options.audioCodecName = options.audioCodec.UTF8String ?: "";
    if (options.mute) _options.flag |= FFMpegFlag_ForceNoAudio;
    if (options.hardware) _options.flag |= AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
    try {
        try { [self prepare]; }
        catch (const std::exception&) {
            if (!options.hardware) throw;
            [self prepareSoftware];
        }
    } catch (const std::exception& ex) { errorOut(error, @(ex.what())); return nil; }
    return self;
}
- (FrameDataCallBack)frameCallback {
    return [self](const unsigned char *bytes, int pitch, int rows) {
        if (!bytes || pitch <= 0 || rows <= 0) throw std::runtime_error("Invalid video frame");
        self->_frameWidth = pitch / 4;
        self->_frameHeight = rows;
        self->_rowBytes = pitch;
        self->_rgba = [NSData dataWithBytes:bytes length:static_cast<size_t>(pitch) * rows];
    };
}
- (void)prepare {
    _session = std::make_shared<Session>();
    _session->source = _data;
    auto& core = _session->core;
    if (_data) {
        core = std::make_unique<FFMpegPlayback>((uint8_t *)_data.bytes, _data.length, _options);
    } else {
        if (!_path.length) throw std::runtime_error("Missing video path");
        core = std::make_unique<FFMpegPlayback>(std::string(_path.UTF8String), _options);
    }
    core->decoder().set_volume(_volume);
    core->decoder().set_audioTempo(_tempo);
    if (core->startVideoPlayback(_start, _accurate) < 0 ||
        (_wait && core->waitForFirstFrame([self frameCallback]) < 0))
        throw std::runtime_error("Cannot open first video frame");
}
- (void)prepareSoftware {
    [_engine stop];
    _engine = nil;
    _session.reset();
    _rgba = nil; _frameWidth = _frameHeight = 0;
    _options.flag &= ~FFMpegFlag_HWDeviceMask;
    [self prepare];
}
- (void)makeAudioOutput {
    auto session = _session;
    AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:TARGET_SAMPLE_RATE channels:2];
    auto pcm = std::make_shared<std::array<int16_t, 65536>>();
    AVAudioSourceNode *audio = [[AVAudioSourceNode alloc] initWithFormat:format
        renderBlock:^OSStatus(BOOL *silence, const AudioTimeStamp *, AVAudioFrameCount frames, AudioBufferList *buffers) {
            if (buffers->mNumberBuffers != 2 || frames > pcm->size() / 2) return kAudio_ParamError;
            int written = 0;
            try {
                written = session->core->decoder().audio_fillData(reinterpret_cast<uint8_t *>(pcm->data()), frames * 4,
                    std::memset, [](void *dst, const void *src, size_t size, int volume) {
                        SDL_MixAudioFormat((Uint8 *)dst, (const Uint8 *)src, AUDIO_S16SYS, size, volume);
                    });
            } catch (...) {
                session->audioFailed = true;
                std::fill_n(pcm->data(), frames * 2, 0);
            }
            for (unsigned channel = 0; channel < 2; ++channel) {
                auto output = static_cast<float *>(buffers->mBuffers[channel].mData);
                for (unsigned i = 0; i < frames; ++i) output[i] = (*pcm)[i * 2 + channel] / 32768.f;
            }
            *silence = written == 0;
            return noErr;
        }];
    _engine = [[AVAudioEngine alloc] init];
    [_engine attachNode:audio];
    [_engine connect:audio to:_engine.mainMixerNode format:format];
}
- (BOOL)play:(BOOL)value error:(NSError **)error {
    _playing = value;
    BOOL run = value && !self.opening;
    _session->core->decoder().set_pause(!run);
    if (!run) { [_engine pause]; return YES; }
    if (!_session->core->decoder().has_audio()) return YES;
    if (!_engine) [self makeAudioOutput];
    if (_engine.running || [_engine startAndReturnError:error]) return YES;
    _session->core->decoder().set_pause(true);
    _playing = NO;
    return NO;
}
- (void)setVolume:(int)value { _volume = value; _session->core->decoder().set_volume(value); }
- (BOOL)setTempo:(float)value error:(NSError **)error {
    try {
        if (!std::isfinite(value) || value <= 0 || value > 32) throw std::runtime_error("Invalid playback tempo");
        _session->core->decoder().set_audioTempo(value); _tempo = value; return YES;
    } catch (const std::exception& ex) { errorOut(error, @(ex.what())); return NO; }
}
- (BOOL)seek:(int64_t)ms flags:(int)flags accurate:(BOOL)accurate error:(NSError **)error {
    try {
        [_engine pause];
        if (_session->core->seek(MAX(0, ms), flags, accurate, [self frameCallback]) < 0)
            throw std::runtime_error("Video seek failed");
    } catch (const std::exception& ex) {
        [self play:_playing error:nullptr];
        errorOut(error, @(ex.what())); return NO;
    }
    return [self play:_playing error:error];
}
- (OFEVideoTick)tick:(NSError **)error {
    const BOOL opening = self.opening;
    if (!_playing && !opening) return OFEVideoIdle;
    try {
        if (_session->audioFailed) throw std::runtime_error("Audio decode failed");
        NSData *previous = _rgba;
        try {
            const int result = _session->core->get_nextFrame([self frameCallback], true);
            if (result < 0 && (opening || result != END_OF_QUEUE))
                throw std::runtime_error("Video decode failed");
        } catch (const std::exception&) {
            if (!opening || !(_options.flag & FFMpegFlag_HWDeviceMask)) throw;
            [self prepareSoftware];
        }
        if (opening && !self.opening && ![self play:_playing error:error]) return OFEVideoError;
        if (previous != _rgba) return OFEVideoFrame;
        return _session->core->decoder().playback_finished() ? OFEVideoEnd : OFEVideoIdle;
    } catch (const std::exception& ex) { errorOut(error, @(ex.what())); return OFEVideoError; }
}
- (int)width { return _frameWidth ?: _session->core->decoder().get_width(); }
- (int)height { return _frameHeight ?: _session->core->decoder().get_height(); }
- (BOOL)hardware { return _session->core->decoder().get_hwDeviceType() == AV_HWDEVICE_TYPE_VIDEOTOOLBOX; }
- (BOOL)opening { return _session->core->firstFramePending(); }
- (int64_t)position { return _session->core->decoder().get_videoPosition(); }
- (int64_t)duration { return _session->core->decoder().get_videoDuration(); }
- (CGImageRef)copyImage {
    if (!_rgba) return NULL;
    CGDataProviderRef data = CGDataProviderCreateWithCFData((__bridge CFDataRef)_rgba);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGImageRef image = CGImageCreate(self.width, self.height, 8, 32, _rowBytes, space,
        kCGBitmapByteOrder32Big | kCGImageAlphaLast, data, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(data);
    return image;
}
- (void)dealloc { [_engine stop]; }
@end
