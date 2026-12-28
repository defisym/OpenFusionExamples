#include <jni.h>
#include <string>
#include <vector>
#include "NeoStrRuntime.h"
#include "UnicodeConversion.h"

namespace {
struct Units {
    std::u16string text;
    Units(JNIEnv* env, jstring value) {
        if (!value) return;
        text.resize(env->GetStringLength(value));
        if (!text.empty()) env->GetStringRegion(value, 0, jsize(text.size()), reinterpret_cast<jchar*>(text.data()));
    }
    NeoStrString16 view() const { return {reinterpret_cast<const uint16_t*>(text.data()), uint32_t(text.size())}; }
};

// No JNIEnv, local reference or pending exception escapes the synchronous call.
struct Call {
    JNIEnv* env;
    jobject self;
    jclass cls;

    jmethodID method(const char* name, const char* signature) {
        return env->ExceptionCheck() ? nullptr : env->GetMethodID(cls, name, signature);
    }
    static void event(void* ctx, int32_t id) {
        auto& c = *static_cast<Call*>(ctx);
        if (auto fn = c.method("onEvent", "(I)V")) c.env->CallVoidMethod(c.self, fn, id);
    }
    static int32_t active(void* ctx, int32_t fixed, int32_t frame, int32_t direction, int32_t animation) {
        auto& c = *static_cast<Call*>(ctx);
        auto fn = c.method("activeImage", "(IIII)I");
        return fn ? c.env->CallIntMethod(c.self, fn, fixed, frame, direction, animation) : -1;
    }
    static uint32_t texture(void* ctx, int32_t w, int32_t h) {
        auto& c = *static_cast<Call*>(ctx);
        auto fn = c.method("prepare", "(II)I");
        return fn ? c.env->CallIntMethod(c.self, fn, w, h) : 0;
    }
    static void blit(void* ctx, int32_t image, int32_t x, int32_t y, int32_t w, int32_t h, int32_t smooth) {
        auto& c = *static_cast<Call*>(ctx);
        if (auto fn = c.method("blit", "(IIIIII)V")) c.env->CallVoidMethod(c.self, fn, image, x, y, w, h, smooth);
    }
    static void string(void* ctx, NeoStrString16 s) {
        auto& c = *static_cast<Call*>(ctx);
        if (auto fn = c.method("setResult", "(Ljava/lang/String;)V")) {
            auto value = c.env->NewString(s.data, jsize(s.size));
            if (value) c.env->CallVoidMethod(c.self, fn, value);
        }
    }
    NeoStrHost host{this, event, active, texture, blit, string};
};
}

#define JNI_FN(name) Java_Extensions_CRunNeoStr_##name
extern "C" {
JNIEXPORT jlong JNICALL JNI_FN(newApp)(JNIEnv*, jclass) {
    return reinterpret_cast<jlong>(NeoStr_CreateApp());
}
JNIEXPORT void JNICALL JNI_FN(endApp)(JNIEnv*, jclass, jlong app) {
    NeoStr_DestroyApp(reinterpret_cast<NeoStrApp*>(app));
}
JNIEXPORT jlong JNICALL JNI_FN(create)(JNIEnv* env, jclass, jlong app, jbyteArray data, jstring text) {
    if (!app || !data || env->GetArrayLength(data) != 228) return 0;
    uint8_t properties[228];
    env->GetByteArrayRegion(data, 0, sizeof(properties), reinterpret_cast<jbyte*>(properties));
    try {
        const Units input(env, text);
        return reinterpret_cast<jlong>(NeoStr_Create(reinterpret_cast<NeoStrApp*>(app),
            properties, sizeof(properties), input.view()));
    } catch (...) { return 0; }
}
JNIEXPORT void JNICALL JNI_FN(destroy)(JNIEnv*, jclass, jlong id) {
    NeoStr_Destroy(reinterpret_cast<NeoStrInstance*>(id));
}
JNIEXPORT jboolean JNICALL JNI_FN(view)(JNIEnv* env, jclass, jlong id, jintArray fields, jfloatArray transform) {
    NeoStrView v{};
    if (!NeoStr_View(reinterpret_cast<NeoStrInstance*>(id), &v)) return false;
    const jint values[]{v.width, v.height, v.hotX, v.hotY, v.fontHeight, v.weight, v.decoration, v.rgb};
    const jfloat zoom[]{v.sx, v.sy, v.angle};
    env->SetIntArrayRegion(fields, 0, 8, values);
    env->SetFloatArrayRegion(transform, 0, 3, zoom);
    return !env->ExceptionCheck();
}
JNIEXPORT jdouble JNICALL JNI_FN(call)(JNIEnv* env, jobject self, jlong id, jint operation, jint code,
    jdouble a, jdouble b, jdouble c, jstring text) {
    try {
        Call callback{env, self, env->GetObjectClass(self)};
        const Units value(env, text);
        const NeoStrArgs input{{a, b, c}, {value.view(), {}}};
        return NeoStr_Call(reinterpret_cast<NeoStrInstance*>(id), &callback.host, operation, code, &input);
    } catch (...) { return 0; }
}
JNIEXPORT jboolean JNICALL JNI_FN(font)(JNIEnv* env, jobject self, jlong id, jstring path, jbyteArray bytes,
    jstring password, jint index) {
    try {
        Call callback{env, self, env->GetObjectClass(self)};
        const Units key(env, password);
        const auto file = to_utf8_string(to_utf32_string(Units(env, path).text));
        const auto size = bytes ? env->GetArrayLength(bytes) : 0;
        jbyte* data = bytes ? env->GetByteArrayElements(bytes, nullptr) : nullptr;
        if (bytes && !data) return false;
        const bool ok = NeoStr_Font(reinterpret_cast<NeoStrInstance*>(id), &callback.host,
            path ? file.c_str() : nullptr, reinterpret_cast<const uint8_t*>(data), size, key.view(), index);
        if (data) env->ReleaseByteArrayElements(bytes, data, JNI_ABORT);
        return ok;
    } catch (...) { return false; }
}
}
