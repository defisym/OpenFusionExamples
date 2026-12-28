#import "OFEVideoPlayer.h"
#import <AVFAudio/AVFAudio.h>
#include "AudioOutput.h"
#include "FFMpegPlayback.h"
#include "FFMpegMobileInput.h"
#include "Encryption/KeyGen.h"
#include "Encryption/Core.h"
#include "FFMpegAVIO.h"

@implementation OFEVideoOptions {
    std::shared_ptr<std::atomic_bool> _cancel;
}
- (void)cancelOpening { _cancel->store(true); }
- (std::shared_ptr<std::atomic_bool>)openingFlag { return _cancel; }
- (instancetype)init {
    if ((self = [super init])) {
        _cancel = std::make_shared<std::atomic_bool>(false);
        _accurate = YES;
        _videoCodec = _audioCodec = @"";
    }
    return self;
}
@end

namespace {
auto material(NSString *password) {
    std::u16string text(password.length, 0);
    [password getCharacters:reinterpret_cast<unichar *>(text.data()) range:NSMakeRange(0, password.length)];
    return encryption::keygen::from_utf16(text);
}
struct Session {
    // A memory-backed FFMpeg borrows these bytes until after its destructor runs.
    NSData *source;
    ofe::audio::PCMOutputClock clock;
    std::atomic<double> byteOrigin{0};
    bool anchorByteSeek = false;
    std::unique_ptr<FFMpegPlayback> core;
    std::unique_ptr<ofe::ios::AudioOutput> audio;

    ~Session() {
        if (core) core->decoder().interruptVideoRead(true);
        // audio joins before core is destroyed. The video worker can still read clock.
    }

    void configureAudio(double duration) {
        auto& decoder = core->decoder();
        audio = std::make_unique<ofe::ios::AudioOutput>(TARGET_SAMPLE_RATE, duration, clock,
            [this](uint8_t* data, size_t frames) {
                auto& decoder = core->decoder();
                constexpr int frameBytes = 2 * sizeof(int16_t);
                const double step = static_cast<double>(decoder.get_audioTempo()) / TARGET_SAMPLE_RATE;
                const int bytes = decoder.audio_fillData(data, static_cast<int>(frames * frameBytes),
                    std::memset, [](void* dst, const void* src, size_t len, int) { std::memcpy(dst, src, len); });
                const bool end = decoder.audio_finished();
                if (anchorByteSeek && (bytes || end)) {
                    byteOrigin = decoder.get_playbackClock() / 1000.;
                    anchorByteSeek = false;
                }
                return ofe::audio::PCMBuffer::FillResult{static_cast<size_t>(bytes / frameBytes), step, end};
            });
        audio->setGain(decoder.get_sdl_volume() / 128.f);
        resetAudio();
    }

    void resetAudio(bool byteSeek = false) {
        if (!audio) return;
        audio->reset(byteSeek ? 0. : core->decoder().get_playbackClock() / 1000.);
        byteOrigin = 0;
        anchorByteSeek = byteSeek;
    }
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
    OFEVideoOptions *_playbackOptions;
    BOOL _playing;
    int64_t _start;
    AVAudioEngine *_engine;
    float _tempo;
    int _volume, _frameWidth, _frameHeight;
}

+ (NSData *)decryptData:(NSData *)data password:(NSString *)password error:(NSError **)error {
    if (!password.length) return data;
    try {
        auto bytes = encryption::transform_buffer(material(password), encryption::Mode::decrypt,
                                                  static_cast<const uint8_t *>(data.bytes), data.length);
        return [NSData dataWithBytes:bytes.data() length:bytes.size()];
    } catch (const std::exception& ex) { errorOut(error, @(ex.what())); return nil; }
}

- (instancetype)initWithPath:(NSString *)path data:(NSData *)data options:(OFEVideoOptions *)options
                   position:(int64_t)ms error:(NSError **)error {
    return [self initWithPath:path data:data password:@"" options:options position:ms error:error];
}
- (instancetype)initWithPath:(NSString *)path data:(NSData *)data password:(NSString *)password
                    options:(OFEVideoOptions *)options position:(int64_t)ms error:(NSError **)error {
    if (!(self = [super init])) return nil;
    _path = [path copy];
    _data = [data copy];
    _start = ms;
    _playbackOptions = options;
    _options.cancelOpen = [options openingFlag];
    _volume = 100;
    _tempo = 1;
    _options.outputFormat = AV_PIX_FMT_RGBA;
    _options.SetThreadCount(std::clamp(options.threads, 0, 16));
    _options.videoCodecName = options.videoCodec.UTF8String ?: "";
    _options.audioCodecName = options.audioCodec.UTF8String ?: "";
    if (options.mute) _options.flag |= FFMpegFlag_ForceNoAudio;
    if (options.hardware) _options.flag |= AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
    try {
        if (password.length) {
            ofe::files::Source source;
            if (_data) {
                // The session retains the immutable ciphertext for all decoder cursors.
                source = std::make_shared<ofe::files::MemorySource>(
                    static_cast<const uint8_t *>(_data.bytes), _data.length);
            } else {
                source = ofe::files::openRead(_path.fileSystemRepresentation);
            }

            _options.createInput = ofe::avio::makeInput<encryption::DecryptReader>(source, material(password));
        } else if (!_data && _path.length) {
            ofe::mobile::configureNetworkInput(_options, _path.UTF8String ?: "");
        }
        [self prepare];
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
    auto create = [self](const FFMpegOptions& options) {
        if (self->_data && !options.createInput)
            return std::make_unique<FFMpegPlayback>((uint8_t *)self->_data.bytes, self->_data.length, options);
        if (!self->_path.length) throw std::runtime_error("Missing video path");
        return std::make_unique<FFMpegPlayback>(std::string(self->_path.UTF8String), options);
    };
    core = create(_options);
    core->decoder().set_volume(_volume);
    if (core->decoder().set_audioTempo(_tempo) < 0)
        throw std::runtime_error("Cannot initialize audio tempo");
    // Install before open starts the video worker. Session outlives both workers.
    if (core->decoder().has_audio()) {
        core->setOutputClock([session = _session.get()] {
            return session->byteOrigin.load() + session->clock.position();
        });
    }
    const int result = FFMpegPlayback::openWithFallback(core, _options, create, _start,
                                                        _playbackOptions.accurate, [self frameCallback]);
    if (result < 0) throw FFMpegException(FFMpegException_DecodeFailed, result);
    if (core->decoder().has_audio())
        _session->configureAudio([AVAudioSession sharedInstance].IOBufferDuration);
}
- (void)makeAudioOutput {
    auto session = _session;
    AVAudioFormat *format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:TARGET_SAMPLE_RATE channels:2];
    AVAudioSourceNode *audio = [[AVAudioSourceNode alloc] initWithFormat:format
        renderBlock:^OSStatus(BOOL *silence, const AudioTimeStamp *, AVAudioFrameCount frames, AudioBufferList *buffers) {
            if (buffers->mNumberBuffers != 2) return kAudio_ParamError;
            for (unsigned i = 0; i < 2; ++i) {
                if (!buffers->mBuffers[i].mData || buffers->mBuffers[i].mDataByteSize < frames * sizeof(float))
                    return kAudio_ParamError;
            }
            auto* left = static_cast<float*>(buffers->mBuffers[0].mData);
            auto* right = static_cast<float*>(buffers->mBuffers[1].mData);
            try {
                *silence = session->audio->render(left, right, frames) == 0;
            } catch (...) {
                std::fill_n(left, frames, 0.f);
                std::fill_n(right, frames, 0.f);
                *silence = YES;
                session->audioFailed = true;
            }
            return noErr;
        }];
    _engine = [[AVAudioEngine alloc] init];
    [_engine attachNode:audio];
    [_engine connect:audio to:_engine.mainMixerNode format:format];
}
- (BOOL)play:(BOOL)value error:(NSError **)error {
    auto& session = *_session;
    _playing = value;
    if (!value) {
        [_engine pause];
        if (session.audio) session.audio->suspend();
        session.core->decoder().set_pause(true);
        return YES;
    }
    session.core->decoder().set_pause(false);
    if (!session.audio) return YES;
    if (!_engine) [self makeAudioOutput];
    session.audio->resume(_tempo);
    if (_engine.running || [_engine startAndReturnError:error]) return YES;
    session.audio->suspend();
    session.core->decoder().set_pause(true);
    _playing = NO;
    return NO;
}
- (void)setVolume:(int)value {
    _volume = value;
    auto& decoder = _session->core->decoder();
    decoder.set_volume(value);
    if (_session->audio) _session->audio->setGain(decoder.get_sdl_volume() / 128.f);
}
- (BOOL)setTempo:(float)value error:(NSError **)error {
    if (!std::isfinite(value) || value <= 0 || value > 32) {
        errorOut(error, @"Invalid playback tempo"); return NO;
    }
    if (value == _tempo) return YES;
    auto& session = *_session;
    try {
        if (session.audio) session.audio->pause();
        auto& decoder = session.core->decoder();
        if (decoder.set_audioTempo(value) < 0) throw std::runtime_error("Cannot change audio tempo");
        _tempo = decoder.get_audioTempo();
    } catch (const std::exception& ex) {
        if (_playing && session.audio) session.audio->resume(_tempo);
        errorOut(error, @(ex.what())); return NO;
    }
    if (_playing && session.audio) session.audio->resume(_tempo);
    return YES;
}
- (BOOL)seek:(int64_t)ms flags:(int)flags accurate:(BOOL)accurate error:(NSError **)error {
    try {
        [_engine pause];
        if (_session->audio) _session->audio->pause();
        if (_session->core->seek(MAX(0, ms), flags, accurate, [self frameCallback]) < 0)
            throw std::runtime_error("Video seek failed");
        _session->resetAudio((SeekFlagBits(flags) & AVSEEK_FLAG_BYTE) != 0);
    } catch (const std::exception& ex) {
        [self play:_playing error:nullptr];
        errorOut(error, @(ex.what())); return NO;
    }
    return [self play:_playing error:error];
}
- (OFEVideoTick)tick:(NSError **)error {
    if (!_playing) return OFEVideoIdle;
    try {
        if (_session->audioFailed) throw std::runtime_error("Audio render failed");
        const bool pending = _session->audio && _session->audio->pending();
        const int events = _session->core->tick(_playbackOptions.loop, _playbackOptions.accurate,
                                                [self frameCallback], pending);
        if (events < 0) throw FFMpegException(FFMpegException_DecodeFailed, events);
        if ((events & FFMpegPlayback::Looped) && _session->audio) {
            _session->resetAudio();
            _session->audio->resume(_tempo);
        }
        return static_cast<OFEVideoTick>(events);
    } catch (const std::exception& ex) { errorOut(error, @(ex.what())); return OFEVideoError; }
}
- (int)width { return _frameWidth ?: _session->core->decoder().get_width(); }
- (int)height { return _frameHeight ?: _session->core->decoder().get_height(); }
- (BOOL)hardware { return _session->core->decoder().get_hwDeviceType() == AV_HWDEVICE_TYPE_VIDEOTOOLBOX; }
- (int64_t)position { return _session->core->decoder().get_videoPosition(); }
- (int64_t)duration { return _session->core->decoder().get_videoDuration(); }
- (CGImageRef)copyImage {
    NSData *frame = self.rgba;
    if (!frame) return NULL;
    CGDataProviderRef data = CGDataProviderCreateWithCFData((__bridge CFDataRef)frame);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGImageRef image = CGImageCreate(self.width, self.height, 8, 32, _rowBytes, space,
        kCGBitmapByteOrder32Big | kCGImageAlphaLast, data, NULL, false, kCGRenderingIntentDefault);
    CGColorSpaceRelease(space);
    CGDataProviderRelease(data);
    return image;
}
- (void)dealloc { [_engine stop]; }
@end
