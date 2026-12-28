#include "CryptoReader.h"
#include "FFMpegPlayback.h"
#include "FFMpegMobileInput.h"
#include "FFMpegAdapterAndroid.h"
#include "CopyAdapter.h"
#include "SDLBufferedPCM.h"
#include <jni.h>
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#ifdef __ANDROID__
#include <android/log.h>
#include <pthread.h>
#include <cstdio>
extern "C" {
#include <libavcodec/jni.h>
}
#endif
namespace {
std::mutex registryMutex;
struct Session {
    JavaVM* vm = nullptr;
    jobject surface = nullptr;
    std::string path;
    std::atomic_bool interruptIO{false};
    std::atomic<double> byteOrigin{0};
    bool anchorByteSeek = false;
    FFMpegOptions options;
    std::unique_ptr<FFMpegPlayback> player;
    std::vector<uint8_t> pixels;
    int frameWidth = 0, frameHeight = 0;
    uint64_t client = 0;
    std::unique_ptr<ofe::audio::SDLBufferedPCM> pcm;
    bool playing = false, suspended = false;
    float volume = 1, speed = 1;
    ~Session() {
        interruptIO = true;
        if (player) player->decoder().interruptVideoRead(true);
        pcm.reset();
        if (client) OFEAudio_Release(client);
        player.reset();
        // The registry and each temporary Session owner are released by JNI callers.
        JNIEnv* env = nullptr;
        if (surface && vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK)
            env->DeleteGlobalRef(surface);
    }
    FrameDataCallBack frame() {
        return [this](const unsigned char* data, int stride, int height) {
            // Software output is RGBA with four-byte row alignment. Surface frames pass width directly.
            if (height <= 0 || stride <= 0 || (data && stride % 4 != 0))
                throw std::runtime_error("Invalid decoded video dimensions");
            if (data) {
                if (static_cast<size_t>(height) > INT32_MAX / stride)
                    throw std::runtime_error("Decoded frame exceeds Java buffer capacity");
                const size_t bytes = static_cast<size_t>(stride) * height;
                pixels.assign(data, data + bytes);
            } else {
                pixels.clear();
            }
            frameWidth = data ? stride / 4 : stride;
            frameHeight = height;
        };
    }
    void initAudio(JNIEnv* env) {
        if (!player->decoder().has_audio()) return;
        client = OFEAudio_Acquire();
        if (!client) throw std::runtime_error("Cannot acquire shared Mixer X output");
        constexpr size_t mixerFrames = 1024;
        size_t blockFrames = mixerFrames;
#ifdef __ANDROID__
        // Match SDLAudioManager.open: Mixer X reports its callback size, not the
        // larger AudioTrack write that SDL assembles from consecutive callbacks.
        int rate = 44100;
        OFEAudio_GetSpec(&rate, nullptr, nullptr);
        auto track = env->FindClass("android/media/AudioTrack");
        if (!track) throw std::runtime_error("AudioTrack unavailable");
        auto minimum = env->GetStaticMethodID(track, "getMinBufferSize", "(III)I");
        if (!minimum) throw std::runtime_error("AudioTrack.getMinBufferSize unavailable");
        constexpr jint stereo = 12, pcm16 = 2; // CHANNEL_OUT_STEREO, ENCODING_PCM_16BIT
        const int bytes = env->CallStaticIntMethod(track, minimum, rate, stereo, pcm16);
        env->DeleteLocalRef(track);
        if (env->ExceptionCheck()) throw std::runtime_error("Cannot query AudioTrack buffer");
        constexpr auto frameBytes = ofe::audio::SDLBufferedPCM::frameBytes;
        const size_t deviceFrames = bytes > 0
            ? std::max(mixerFrames, (static_cast<size_t>(bytes) + frameBytes - 1) / frameBytes)
            : mixerFrames;
        const size_t burst = (deviceFrames + mixerFrames - 1) / mixerFrames * mixerFrames;
        const size_t sourceFrames = (burst * 44100ULL + rate - 1) / rate;
        blockFrames = (sourceFrames + mixerFrames - 1) / mixerFrames * mixerFrames;
        __android_log_print(ANDROID_LOG_DEBUG, "OFE.PCM", "rate=%d device=%zu block=%zu count=2",
                            rate, deviceFrames, blockFrames);
#endif
        pcm = std::make_unique<ofe::audio::SDLBufferedPCM>(blockFrames, 2,
            [this](uint8_t* data, size_t frames) {
#ifdef __ANDROID__
                [[maybe_unused]] static thread_local const int named =
                    pthread_setname_np(pthread_self(), "OFE.FFmpeg.PCM");
#endif
                auto& decoder = player->decoder();
                constexpr auto frameBytes = ofe::audio::SDLBufferedPCM::frameBytes;
                const auto secondsPerFrame = decoder.get_audioTempo() / static_cast<double>(TARGET_SAMPLE_RATE);
                const auto bytes = decoder.audio_fillData(data, static_cast<int>(frames * frameBytes),
                    std::memset, [](void* dst, const void* src, size_t size, int) {
                        std::memcpy(dst, src, size);
                    });
                if (anchorByteSeek && (bytes || decoder.audio_finished())) {
                    byteOrigin = decoder.get_playbackClock() / 1000.;
                    anchorByteSeek = false;
                }
                return ofe::audio::PCMBuffer::FillResult{
                    static_cast<size_t>(bytes) / frameBytes, secondsPerFrame, decoder.audio_finished()};
            });
        player->setOutputClock([this, clock = pcm->outputClock()] {
            return byteOrigin.load() + clock();
        });
        state();
    }

    void prepareSeek() {
        // Interrupt both custom HTTPS I/O and decoder jobs before waiting for
        // either worker. The seek itself must be able to open a new Range.
        interruptIO = true;
        player->decoder().interruptVideoRead(true);
        struct Restore {
            Session& owner;
            ~Restore() {
                owner.player->decoder().interruptVideoRead(false);
                owner.interruptIO = false;
            }
        } restore{*this};
        if (pcm) pcm->pause();
        player->stopVideoReads();
    }

    void resetAudio(bool byteSeek = false) {
        if (!pcm) return;
        byteOrigin = 0;
        anchorByteSeek = byteSeek;
        pcm->reset(byteSeek ? 0. : player->decoder().get_playbackClock());
    }

    void applyVolume() {
        if (pcm) pcm->setVolume(static_cast<int>(std::clamp(volume, 0.f, 1.f) * SDL_MIX_MAXVOLUME));
    }

    void state() {
        const bool running = playing && !suspended;
        auto& decoder = player->decoder();
        if (!pcm) {
            decoder.set_pause(!running);
            return;
        }
        applyVolume();
        // Pausing the output and scheduler does not require the decoder's
        // audio lock. A pending network read may complete into the queue.
        if (running) {
            if (decoder.get_pause()) decoder.set_pause(false);
            pcm->resume(speed);
        } else pcm->suspend();
        OFEAudio_SetSuspended(client, !running);
    }
};
std::unordered_map<jlong, std::shared_ptr<Session>> players;
jlong nextId = 1;
// Java scopes each background open to its executor thread. No JNI references
// or session handles escape before construction succeeds.
thread_local std::shared_ptr<std::atomic_bool> openingFlag;
std::unordered_map<jlong, std::shared_ptr<std::atomic_bool>> openings;
std::shared_ptr<Session> get(jlong id) {
    std::lock_guard lock(registryMutex);
    auto it = players.find(id);
    if (it == players.end()) throw std::runtime_error("FFmpeg player is closed");
    return it->second;
}
std::string utf8(JNIEnv* env, jstring value) {
    if (!value) return {};
    // FFmpeg filenames are UTF-8, not JNI modified UTF-8.
    const jchar* chars = env->GetStringChars(value, nullptr);
    if (!chars) throw std::bad_alloc();
    std::string out;
    for (jsize i = 0, size = env->GetStringLength(value); i < size; ++i) {
        uint32_t c = chars[i];
        if (c >= 0xd800 && c <= 0xdbff && i + 1 < size && chars[i+1] >= 0xdc00 && chars[i+1] <= 0xdfff)
            c = 0x10000 + ((c - 0xd800) << 10) + (chars[++i] - 0xdc00);
        else if (c >= 0xd800 && c <= 0xdfff) c = 0xfffd;
        if (!c) { env->ReleaseStringChars(value, chars); throw std::runtime_error("NUL in FFmpeg filename"); }
        if (c < 0x80) out += static_cast<char>(c);
        else if (c < 0x800) { out += static_cast<char>(0xc0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 63)); }
        else {
            if (c >= 0x10000) out += static_cast<char>(0xf0 | (c >> 18));
            out += static_cast<char>((c >= 0x10000 ? 0x80 : 0xe0) | ((c >> 12) & (c >= 0x10000 ? 63 : 15)));
            out += static_cast<char>(0x80 | ((c >> 6) & 63)); out += static_cast<char>(0x80 | (c & 63));
        }
    }
    env->ReleaseStringChars(value, chars); return out;
}
void fail(JNIEnv* env, const char* message) {
    if (!env->ExceptionCheck()) env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), message);
}
}
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
#ifdef __ANDROID__
    if (av_jni_set_java_vm(vm, nullptr) < 0) return JNI_ERR;
    av_log_set_callback([](void*, int level, const char* format, va_list args) {
        if (level > AV_LOG_WARNING) return;
        char text[1024]; vsnprintf(text, sizeof(text), format, args);
        __android_log_write(level <= AV_LOG_ERROR ? ANDROID_LOG_ERROR : ANDROID_LOG_WARN, "OFE.FFMpeg.Native", text);
    });
#else
    (void)vm;
#endif
    return JNI_VERSION_1_6;
}
#define JNI_NAME(name) Java__1DeLib_FFMpegPlayer_##name
extern "C" JNIEXPORT void JNICALL JNI_NAME(beginOpening)(JNIEnv* env, jclass, jlong id) {
    try {
        auto flag = std::make_shared<std::atomic_bool>(false);
        std::lock_guard lock(registryMutex);
        openings.emplace(id, flag);
        openingFlag = std::move(flag);
    } catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(cancelOpening)(JNIEnv*, jclass, jlong id) {
    std::lock_guard lock(registryMutex);
    const auto it = openings.find(id);
    if (it != openings.end()) it->second->store(true);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(endOpening)(JNIEnv*, jclass, jlong id) {
    std::lock_guard lock(registryMutex);
    openings.erase(id);
    openingFlag.reset();
}
static jlong openPlayer(JNIEnv* env, jstring path, jobject surface, jint threads,
    jstring video, jstring audio, jboolean mute, jbyteArray material, jstring caFile,
    jint fd = -1, jlong offset = 0, jlong length = -1) {
    try {
        auto session = std::make_shared<Session>();
        auto& options = session->options;
        options.cancelOpen = openingFlag;
        if (surface) {
            if (env->GetJavaVM(&session->vm) != JNI_OK) throw std::runtime_error("Cannot retain Java VM");
            session->surface = env->NewGlobalRef(surface);
            if (!session->surface) throw std::bad_alloc();
#ifdef __ANDROID__
            options.device = std::make_shared<FFMpegDeviceAndroid>(session->surface);
#endif
        }
        options.outputFormat = AV_PIX_FMT_RGBA;
        options.SetThreadCount(threads);
        options.videoCodecName = utf8(env, video);
        options.audioCodecName = utf8(env, audio);
        if (mute) options.flag |= FFMpegFlag_ForceNoAudio;
        if (surface) options.flag |= AV_HWDEVICE_TYPE_MEDIACODEC | FFMpegFlag_CopyToTexture;
        auto& file = session->path;
        file = utf8(env, path);
        if (caFile) {
            ofe::mobile::configureNetworkInput(options, file);
            auto ca = utf8(env, caFile);
            options.createInput = [file, ca, owner = session.get()] {
                AVDictionary* settings = nullptr;
                av_dict_set(&settings, "ca_file", ca.c_str(), 0);
                av_dict_set(&settings, "tls_verify", "1", 0);
                av_dict_set(&settings, "protocol_whitelist", "https,tls,tcp", 0);
                av_dict_set(&settings, "rw_timeout", "15000000", 0);
                AVIOContext* io = nullptr;
                const AVIOInterruptCB interrupt{[](void* value) -> int {
                    auto& s = *static_cast<Session*>(value);
                    return s.interruptIO.load() || (s.options.cancelOpen && s.options.cancelOpen->load());
                }, owner};
                // FFmpeg's async protocol latches cancellation for the lifetime
                // of the input. Direct HTTPS can resume after a seek interruption.
                const int result = avio_open2(&io, file.c_str(), AVIO_FLAG_READ, &interrupt, &settings);
                av_dict_free(&settings);
                if (result < 0) throw FFMpegException(FFMpegException_DecodeFailed, result);
                return ofe::avio::Context(io, [](AVIOContext* context) { avio_closep(&context); });
            };
        } else if (material || fd >= 0) {
            ofe::files::Source source;
#ifndef _WIN32
            if (fd >= 0) source = std::make_shared<ofe::files::FileDescriptorSource>(fd, offset, length);
#else
            if (fd >= 0) throw std::runtime_error("Media descriptors require POSIX");
#endif
            if (!source) source = ofe::files::openRead(file);
            if (material) {
                std::array<uint8_t,32> bytes{};
                if (env->GetArrayLength(material) != 32) throw std::invalid_argument("Invalid key material");
                env->GetByteArrayRegion(material, 0, 32, reinterpret_cast<jbyte*>(bytes.data()));
                if (env->ExceptionCheck()) return 0;
                options.createInput = ofe::avio::makeInput<CryptoReader>(source, bytes);
            } else {
                options.createInput = ofe::avio::makeInput<ofe::files::Reader>(source);
            }
        }
        session->player = std::make_unique<FFMpegPlayback>(file, options);
        session->initAudio(env);
        std::lock_guard lock(registryMutex); auto id = nextId++; players.emplace(id, std::move(session)); return id;
    } catch (const std::exception& e) { fail(env, e.what()); return 0; }
}
extern "C" JNIEXPORT jlong JNICALL JNI_NAME(nOpen)(JNIEnv* env, jclass, jstring path,
    jobject surface, jint threads, jstring video, jstring audio, jboolean mute, jbyteArray material, jstring caFile) {
    return openPlayer(env, path, surface, threads, video, audio, mute, material, caFile);
}
extern "C" JNIEXPORT jlong JNICALL JNI_NAME(nOpenDescriptor)(JNIEnv* env, jclass, jstring uri,
    jobject surface, jint threads, jstring video, jstring audio, jboolean mute, jbyteArray material,
    jint fd, jlong offset, jlong length) {
    if (fd < 0) { fail(env, "Invalid media descriptor"); return 0; }
    return openPlayer(env, uri, surface, threads, video, audio, mute, material, nullptr, fd, offset, length);
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(nClose)(JNIEnv*, jclass, jlong id) {
    std::shared_ptr<Session> removed;
    { std::lock_guard lock(registryMutex); auto it = players.find(id);
      if (it != players.end()) { removed = std::move(it->second); players.erase(it); } }
}
extern "C" JNIEXPORT jlongArray JNICALL JNI_NAME(nInfo)(JNIEnv* env, jclass, jlong id) {
    try {
        auto session = get(id); auto p = &session->player->decoder();
        const bool ready = session->frameWidth > 0;
        jlong values[] = {ready ? session->frameWidth : p->get_width(),
            ready ? session->frameHeight : p->get_height(), p->get_videoDuration(),
            session->player->videoPosition(), p->get_hwDecodeState(), p->get_finishState(), ready};
        auto out = env->NewLongArray(7); if (out) env->SetLongArrayRegion(out, 0, 7, values); return out;
    } catch (const std::exception& e) { fail(env, e.what()); return nullptr; }
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(nStart)(JNIEnv* env, jclass, jlong id,
        jlong ms, jboolean accurate) {
    try {
        auto session = get(id);
        session->prepareSeek();
        session->frameWidth = session->frameHeight = 0;
        session->pixels.clear();
        auto create = [&](const FFMpegOptions& options) {
            return std::make_unique<FFMpegPlayback>(session->path, options);
        };
        const int result = FFMpegPlayback::openWithFallback(session->player, session->options,
                                                            create, ms, accurate, session->frame());
        if (result >= 0) session->resetAudio();
        session->state();
        if (result < 0) throw FFMpegException(FFMpegException_DecodeFailed, result);
    } catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT jint JNICALL JNI_NAME(nNext)(JNIEnv* env, jclass, jlong id,
                                                    jboolean loop, jboolean accurate) {
    try {
        auto session = get(id);
        if (!session->playing || session->suspended) return FFMpegPlayback::Idle;
        const bool pending = session->pcm && session->pcm->pending(session->speed);
        const int events = session->player->tick(loop, accurate, session->frame(), pending);
        if (events < 0) throw FFMpegException(FFMpegException_DecodeFailed, events);
        if ((events & FFMpegPlayback::Looped) && session->pcm) {
            session->resetAudio();
            session->state();
        }
        return events;
    }
    catch (const std::exception& e) {
        fail(env, e.what());
        return -1;
    }
}
extern "C" JNIEXPORT jboolean JNICALL JNI_NAME(nSeek)(JNIEnv* env, jclass, jlong id, jlong ms, jint flags, jboolean accurate) {
    try { auto session = get(id);
        if (ValidSeekFlags(flags)) session->prepareSeek();
        bool updated = false;
        const int result = session->player->seek(ms, flags, accurate, [&](auto data, int pitch, int rows) {
            session->frame()(data, pitch, rows);
            updated = true;
        });
        if (result >= 0) session->resetAudio(SeekFlagBits(flags) & AVSEEK_FLAG_BYTE);
        session->state();
        if (result < 0) throw FFMpegException(FFMpegException_DecodeFailed, result);
        return updated;
    }
    catch (const std::exception& e) { fail(env, e.what()); return JNI_FALSE; }
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(nCopy)(JNIEnv* env, jclass, jlong id, jobject buffer, jboolean premultiply) {
    try {
        auto session = get(id);
        if (!session->frameWidth) {
            if (session->player->get_nextFrame(session->frame()) < 0)
                throw std::runtime_error("Cannot prepare first video frame");
            session->state();
        }
        const auto& pixels = session->pixels;
        auto data = env->GetDirectBufferAddress(buffer);
        auto capacity = env->GetDirectBufferCapacity(buffer);
        if (pixels.empty()) throw std::runtime_error("No software frame available");
        if (!data || capacity < 0 || static_cast<uint64_t>(capacity) < pixels.size()) throw std::runtime_error("RGBA buffer too small");
        AndroidCopyTarget target;
        target.pixels = static_cast<uint8_t*>(data); target.capacity = static_cast<size_t>(capacity);
        target.width = session->frameWidth; target.height = session->frameHeight;
        target.stride = target.width * 4; target.premultiply = premultiply;
        if (!CopyAdapterFactory(AV_HWDEVICE_TYPE_NONE)->CopyTexture(target, pixels.data()))
            throw std::runtime_error("Cannot copy decoded frame");
    } catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT void JNICALL JNI_NAME(nState)(JNIEnv* env, jclass, jlong id, jboolean playing,
    jboolean suspended, jfloat volume, jdouble speed) {
    try {
        auto p = get(id);
        const float requested = static_cast<float>(speed);
        if (p->speed == requested && p->playing == playing && p->suspended == suspended) {
            p->volume = volume;
            p->applyVolume();
            return;
        }
        int result = 0;
        if (p->speed != requested) {
            if (p->pcm) p->pcm->pause();
            result = p->player->decoder().set_audioTempo(requested);
            if (result >= 0) p->speed = p->player->decoder().get_audioTempo();
        }
        p->playing = playing;
        p->suspended = suspended;
        p->volume = volume;
        p->state();
        if (result < 0) fail(env, "FFmpeg tempo change failed");
    }
    catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT jdouble JNICALL JNI_NAME(nClock)(JNIEnv* env, jclass, jlong id) {
    try { auto p = get(id); return (std::max)(0.0, p->player->playbackClock()); }
    catch (const std::exception& e) { fail(env, e.what()); return -1.; }
}
