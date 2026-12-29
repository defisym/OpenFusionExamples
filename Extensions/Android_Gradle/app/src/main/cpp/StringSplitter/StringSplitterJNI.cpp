#include <jni.h>
#include "Events.h"
#include <mutex>
#include <unordered_map>

namespace {
using namespace splitter;
std::mutex lock;
jlong nextId = 1;
std::unordered_map<jlong, std::shared_ptr<Events>> objects;
std::unordered_map<jlong, std::shared_ptr<GlobalData>> caches;

std::shared_ptr<Events> retain(jlong id) {
    std::lock_guard guard(lock);
    return objects.at(id);
}

struct Stopped {};
void check(JNIEnv* env) {
    if (env->ExceptionCheck()) throw Stopped{};
}

Text read(JNIEnv* env, jstring value) {
    if (!value) return {};
    const jsize size = env->GetStringLength(value);
    std::vector<jchar> units(size);
    if (size) env->GetStringRegion(value, 0, size, units.data());
    check(env);
    return Text(units.begin(), units.end());
}

jstring write(JNIEnv* env, std::wstring_view value) {
    if (value.size() > INT32_MAX) throw Stopped{};
    std::vector<jchar> units(value.begin(), value.end());
    auto text = env->NewString(units.data(), static_cast<jsize>(units.size()));
    check(env);
    return text;
}

template<class T, class F>
T call(T fallback, F fn) noexcept {
    try { return fn(); }
    catch (...) { return fallback; } // Any pending Java exception propagates to Fusion.
}
}

#define METHOD(name) JNICALL Java_Extensions_CRunStringSplitter_##name
extern "C" JNIEXPORT jlong METHOD(createCache)(JNIEnv*, jclass) {
    return call<jlong>(0, [] {
        std::lock_guard guard(lock);
        const auto id = nextId++;
        caches.emplace(id, std::make_shared<GlobalData>());
        return id;
    });
}
extern "C" JNIEXPORT jlong METHOD(create)(JNIEnv*, jclass, jlong cache) {
    return call<jlong>(0, [&] {
        std::lock_guard guard(lock);
        auto id = nextId++;
        objects.emplace(id, std::make_shared<Events>(caches.at(cache)));
        return id;
    });
}
extern "C" JNIEXPORT void METHOD(release)(JNIEnv*, jclass, jlong id) {
    std::lock_guard guard(lock);
    objects.erase(id);
    caches.erase(id);
}
extern "C" JNIEXPORT jboolean METHOD(check)(JNIEnv* env, jclass, jlong id, jint op, jstring a, jstring b) {
    return call<jboolean>(JNI_FALSE, [&] {
        return retain(id)->condition(op, read(env, a), read(env, b));
    });
}
extern "C" JNIEXPORT jboolean METHOD(load)(JNIEnv* env, jclass, jlong id, jbyteArray input,
                                         jstring key, jboolean unicode) {
    return call<jboolean>(JNI_FALSE, [&] {
        const auto size = env->GetArrayLength(input);
        std::string bytes(size, '\0');
        if (size) env->GetByteArrayRegion(input, 0, size, reinterpret_cast<jbyte*>(bytes.data()));
        check(env);
        return retain(id)->file(bytes, read(env, key), unicode);
    });
}
extern "C" JNIEXPORT void METHOD(runAction)(JNIEnv* env, jobject self, jlong id, jint op,
                                            jobjectArray strings, jint number) {
    try {
        auto state = retain(id);
        Args args;
        const auto n = strings ? env->GetArrayLength(strings) : 0;
        if (n > 5) return;
        for (int i = 0; i < n; ++i) {
            auto str = static_cast<jstring>(env->GetObjectArrayElement(strings, i));
            check(env);
            args[i] = read(env, str);
            env->DeleteLocalRef(str);
        }
        jmethodID emit = nullptr;
        state->action(op, args, number, [&](int event) {
            if (!emit) {
                auto cls = env->GetObjectClass(self);
                check(env);
                emit = env->GetMethodID(cls, "emit", "(I)Z");
                check(env);
            }
            if (!env->CallBooleanMethod(self, emit, event)) throw Stopped{};
            check(env);
        });
    } catch (...) { /* Invalid patterns leave the event without crossing JNI. */ }
}
extern "C" JNIEXPORT jint METHOD(number)(JNIEnv* env, jclass, jlong id, jint op, jint index,
                                        jstring a, jstring b) {
    return call<jint>(op == 1 || op == 11 || op == 14 ? -1 : 0, [&] {
        return retain(id)->number(op, index, read(env, a), read(env, b));
    });
}
extern "C" JNIEXPORT jstring METHOD(text)(JNIEnv* env, jclass, jlong id, jint op, jint index,
                                          jstring a, jstring b, jstring c) {
    auto result = call<jstring>(nullptr, [&] {
        auto state = retain(id);
        return write(env, state->text(op, index, read(env,a), read(env,b), read(env,c)));
    });
    return result || env->ExceptionCheck() ? result : env->NewString(nullptr, 0);
}
extern "C" JNIEXPORT jobjectArray METHOD(matches)(JNIEnv* env, jclass, jlong id) {
    return call<jobjectArray>(nullptr, [&] {
        auto state = retain(id);
        const auto& items = state->matches();
        auto type = env->FindClass("java/lang/String");
        check(env);
        const auto count = static_cast<jsize>(items.size());
        auto array = env->NewObjectArray(count, type, nullptr);
        check(env);
        for (jsize i = 0; i < count; ++i) {
            auto str = write(env, items[i]);
            env->SetObjectArrayElement(array, i, str);
            env->DeleteLocalRef(str);
            check(env);
        }
        return array;
    });
}
