#include <jni.h>
#include <memory>
#include "FileSystem.h"

namespace {
using ofe::files::FileSystem;

// AndroidFiles publishes the immutable, APK-wide catalog under its class lock.
// No Context, Fusion object, stream or per-application cache is retained.
std::unique_ptr<const FileSystem> catalog;

std::string bytes(JNIEnv* env, jbyteArray array) {
    const auto n = env->GetArrayLength(array);
    std::string value(n, '\0');
    env->GetByteArrayRegion(array, 0, n, reinterpret_cast<jbyte*>(value.data()));
    if (env->ExceptionCheck()) throw std::runtime_error("Read UTF-8 bytes");
    return value;
}

jbyteArray resultBytes(JNIEnv* env, const std::string& text) {
    if (text.size() > 0x7fffffff) throw std::length_error("Oversize file query result");
    const auto length = static_cast<jsize>(text.size());
    auto result = env->NewByteArray(length);
    if (result && length) env->SetByteArrayRegion(result, 0, length,
        reinterpret_cast<const jbyte*>(text.data()));
    return result;
}

void failure(JNIEnv* env, const char* message) {
    if (!env->ExceptionCheck()) {
        if (auto type = env->FindClass("java/io/IOException")) env->ThrowNew(type, message);
    }
}
}

extern "C" JNIEXPORT void JNICALL
Java__1DeLib_AndroidFiles_mount(JNIEnv* env, jclass, jbyteArray index, jbyteArray root) {
    try {
        catalog = std::make_unique<FileSystem>(bytes(env, index), std::filesystem::u8path(bytes(env, root)));
    } catch (...) {
        failure(env, "Cannot mount OFE package");
    }
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java__1DeLib_AndroidFiles_resolve(JNIEnv* env, jclass, jbyteArray input, jboolean write) {
    try {
        if (!catalog) throw std::runtime_error("Missing catalog");
        auto name = bytes(env, input);
        auto file = catalog->resolve(name, write);
        if (file.location == FileSystem::Location::external) return nullptr;
        if (write) file.path = catalog->writePath(name);
        else if (file.location == FileSystem::Location::asset) file.path.insert(0, "asset://");
        else if (file.location == FileSystem::Location::missing) throw std::runtime_error("Unknown asset");

        return resultBytes(env, file.path);
    } catch (...) {
        failure(env, "Cannot resolve OFE file");
        return nullptr;
    }
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java__1DeLib_AndroidFiles_query(JNIEnv* env, jclass, jbyteArray input, jboolean directory) {
    try {
        if (!catalog) throw std::runtime_error("Missing catalog");
        const auto name = bytes(env, input);
        std::string text;
        if (directory) {
            if (!catalog->isDirectory(name)) return nullptr;
            for (const auto& path : catalog->list(name)) {
                text += path;
                text += '\n';
            }
        } else {
            if (!catalog->exists(name)) return nullptr;
            auto file = catalog->resolve(name);
            text = file.logical + '\n' + file.packagedMD5;
        }
        return resultBytes(env, text);
    } catch (...) {
        failure(env, "Cannot query OFE files");
        return nullptr;
    }
}
