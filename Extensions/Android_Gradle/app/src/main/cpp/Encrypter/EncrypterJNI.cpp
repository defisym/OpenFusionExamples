#include <jni.h>
#include <algorithm>
#include "Encryption/CAPI.h"

namespace {
constexpr jsize chunk = 65536;
struct Stream {
    JNIEnv* env;
    jobject object;
    jmethodID method;
    jbyteArray bytes;
};

EncryptionResult readChunk(void* user, uint8_t* buffer, size_t capacity, size_t* count) {
    auto& s = *static_cast<Stream*>(user);
    const auto limit = static_cast<jint>(std::min<size_t>(capacity, chunk));
    const jint n = s.env->CallIntMethod(s.object, s.method, s.bytes, 0, limit);
    if (s.env->ExceptionCheck() || n < -1 || n == 0 || n > limit) return ENCRYPTION_IO_ERROR;
    *count = n == -1 ? 0 : n;
    if (n > 0) s.env->GetByteArrayRegion(s.bytes, 0, n, reinterpret_cast<jbyte*>(buffer));
    return s.env->ExceptionCheck() ? ENCRYPTION_IO_ERROR : ENCRYPTION_OK;
}

EncryptionResult writeChunk(void* user, const uint8_t* data, size_t size) {
    auto& s = *static_cast<Stream*>(user);
    while (size) {
        const auto n = static_cast<jint>(std::min<size_t>(size, chunk));
        s.env->SetByteArrayRegion(s.bytes, 0, n, reinterpret_cast<const jbyte*>(data));
        if (s.env->ExceptionCheck()) return ENCRYPTION_IO_ERROR;
        s.env->CallVoidMethod(s.object, s.method, s.bytes, 0, n);
        if (s.env->ExceptionCheck()) return ENCRYPTION_IO_ERROR;
        data += n;
        size -= n;
    }
    return ENCRYPTION_OK;
}
}

extern "C" JNIEXPORT jboolean JNICALL Java_Extensions_CRunEncrypter_transform(
        JNIEnv* env, jclass, jboolean encrypt, jstring password, jobject input, jobject output) {
    if (!password || !input || !output) return JNI_FALSE;
    // Win32 Fusion uses UTF-16LE and the default 32-bit seed on every mobile ABI.
    const auto length = env->GetStringLength(password);
    const auto* text = env->GetStringChars(password, nullptr);
    if (!text) return JNI_FALSE;
    uint8_t key[ENCRYPTION_AES_KEY_SIZE], iv[ENCRYPTION_AES_IV_SIZE];
    const auto status = Encryption_DeriveKeyAndIv(text, size_t(length) * sizeof(jchar), key, iv);
    env->ReleaseStringChars(password, text);
    if (status != ENCRYPTION_OK) return JNI_FALSE;

    auto in = env->FindClass("java/io/InputStream");
    if (!in) return JNI_FALSE;
    auto read = env->GetMethodID(in, "read", "([BII)I");
    if (!read) return JNI_FALSE;
    auto out = env->FindClass("java/io/OutputStream");
    if (!out) return JNI_FALSE;
    auto write = env->GetMethodID(out, "write", "([BII)V");
    if (!write) return JNI_FALSE;
    auto bytes = env->NewByteArray(chunk);
    if (!bytes) return JNI_FALSE;
    Stream reader{env, input, read, bytes}, writer{env, output, write, bytes};
    const auto transform = encrypt ? Encryption_EncryptReader : Encryption_DecryptReader;
    return transform(key, iv, readChunk, &reader, writeChunk, &writer) == ENCRYPTION_OK;
}
