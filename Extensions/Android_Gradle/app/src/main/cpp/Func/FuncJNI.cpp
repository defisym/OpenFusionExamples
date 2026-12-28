#include "FuncABI.h"
#include <jni.h>
#include <array>
#include <vector>

namespace {
struct Call {
    JNIEnv* env;
    jobject self;
    jobjectArray strings;
    jmethodID dispatch;
};

int fire(void* context, int id) {
    auto& call = *static_cast<Call*>(context);
    auto ok = call.env->CallBooleanMethod(call.self, call.dispatch, id);
    return !call.env->ExceptionCheck() && ok;
}

void result(void* context, const uint16_t* data, uint32_t length) {
    auto& call = *static_cast<Call*>(context);
    auto value = call.env->NewString(data, static_cast<jsize>(length));
    if (value) {
        call.env->SetObjectArrayElement(call.strings, 0, value);
        call.env->DeleteLocalRef(value);
    }
}
}

extern "C" JNIEXPORT jstring JNICALL
Java_Extensions_CRunFunc_signature(JNIEnv* env, jclass, jint group, jint id) {
    const char* types = ofe_func_signature(group, id);
    return types ? env->NewStringUTF(types) : nullptr; // ASCII only
}

extern "C" JNIEXPORT jlong JNICALL
Java_Extensions_CRunFunc_create(JNIEnv*, jclass) {
    return static_cast<jlong>(ofe_func_create());
}

extern "C" JNIEXPORT void JNICALL
Java_Extensions_CRunFunc_destroy(JNIEnv*, jclass, jlong handle) {
    ofe_func_destroy(handle);
}

extern "C" JNIEXPORT jdouble JNICALL
Java_Extensions_CRunFunc_invoke(JNIEnv* env, jobject self, jlong handle, jint group, jint id,
                                jobjectArray strings, jdoubleArray numbers) try {
    auto types = ofe_func_signature(group, id);
    if (!types || !handle) return 0;
    OFEFuncArg args[OFE_FUNC_MAX_ARGS]{};
    std::array<std::vector<jchar>, OFE_FUNC_MAX_ARGS> buffers;
    jdouble values[OFE_FUNC_MAX_ARGS]{};
    if (numbers) {
        env->GetDoubleArrayRegion(numbers, 0, OFE_FUNC_MAX_ARGS, values);
        if (env->ExceptionCheck()) return 0;
    }
    for (int i = 0; types[i + 1]; ++i) {
        args[i].number = values[i];
        if (types[i + 1] != 's') continue;
        auto str = static_cast<jstring>(env->GetObjectArrayElement(strings, i));
        if (env->ExceptionCheck()) return 0;
        if (!str) continue;
        auto n = env->GetStringLength(str);
        auto& buf = buffers[i];
        buf.resize(n);
        if (n) env->GetStringRegion(str, 0, n, buf.data());
        env->DeleteLocalRef(str);
        if (env->ExceptionCheck()) return 0;
        args[i].text = buf.data();
        args[i].length = n;
    }
    Call call{env, self, strings, nullptr};
    if (group == OFE_FUNC_ACTION && (id == 2 || id == 3 || id == 15 || id == 28)) {
        auto cls = env->GetObjectClass(self);
        if (!cls) return 0;
        call.dispatch = env->GetMethodID(cls, "dispatch", "(I)Z");
        if (!call.dispatch) return 0;
    }
    double value = 0;
    ofe_func_invoke(handle, group, id, args, &call, fire, result, &value);
    return value;
} catch (...) {
    if (!env->ExceptionCheck()) {
        auto cls = env->FindClass("java/lang/IllegalStateException");
        if (cls) env->ThrowNew(cls, "Func argument conversion failed");
    }
    return 0;
}
