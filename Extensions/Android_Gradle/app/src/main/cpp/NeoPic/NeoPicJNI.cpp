#include "NeoPicRuntime.h"
#include <jni.h>

namespace {
// Entry points synchronize on NeoPicNative.class. Only the preload reader
// owns a global storage reference. Its worker acquires its own JNIEnv.
std::map<jlong,neopic::Application> apps;
jlong nextId = 1;
neopic::Object& Get(jlong app,jlong id) { return apps.at(app).objects.at(id); }
struct JavaFailure {};
void Check(JNIEnv* e) { if (e->ExceptionCheck()) throw JavaFailure{}; }

template<class T, class F>
T Guard(JNIEnv* e, T fallback, F run) noexcept {
    try { return run(); }
    catch (JavaFailure&) { return fallback; }
    catch (const std::exception& error) {
        if (!e->ExceptionCheck()) {
            auto type = e->FindClass("java/lang/IllegalStateException");
            if (type) e->ThrowNew(type,error.what());
        }
    } catch (...) {
        if (!e->ExceptionCheck()) {
            auto type = e->FindClass("java/lang/IllegalStateException");
            if (type) e->ThrowNew(type,"NeoPic native failure");
        }
    }
    return fallback;
}

std::wstring Wide(JNIEnv* e, jstring name) {
    if (!name) return {};
    std::u16string units(e->GetStringLength(name),0);
    e->GetStringRegion(name,0,jsize(units.size()),reinterpret_cast<jchar*>(units.data()));
    Check(e);
    return utf32_to_wide(to_utf32_string(units));
}
jstring Text(JNIEnv* e, const std::wstring& value) {
    auto units = to_utf16_string(std::wstring_view(value));
    return e->NewString(reinterpret_cast<const jchar*>(units.data()),jsize(units.size()));
}

struct Files final : neopic::Assets {
    JNIEnv* env;
    jobject storage;
    JavaVM* vm = nullptr;
    bool attached = false;
    Files(JNIEnv* e,jobject s) : env(e), storage(s) {}
    ~Files() override {
        if (!vm) return;
        if (!env) vm->GetEnv(reinterpret_cast<void**>(&env),JNI_VERSION_1_6);
        if (env) env->DeleteGlobalRef(storage);
        if (attached) vm->DetachCurrentThread();
    }
    std::unique_ptr<neopic::Assets> Worker() override {
        auto copy = std::make_unique<Files>(nullptr,nullptr);
        if (env->GetJavaVM(&copy->vm) != JNI_OK) throw std::runtime_error("Missing JVM");
        copy->storage = env->NewGlobalRef(storage);
        Check(env);
        return copy;
    }
    void Attach() {
        if (env) return;
#ifdef __ANDROID__
        const int rc = vm->AttachCurrentThread(&env,nullptr);
#else
        const int rc = vm->AttachCurrentThread(reinterpret_cast<void**>(&env),nullptr);
#endif
        if (rc != JNI_OK) throw std::runtime_error("Cannot attach NeoPic worker");
        attached = true;
    }
    void Checked() {
        if (!env->ExceptionCheck()) return;
        if (!vm) throw JavaFailure{};
        // A background read has no Java caller. Skip bad files without
        // carrying a pending exception into the next JNI call.
        env->ExceptionClear();
        throw std::runtime_error("NeoPic background read failed");
    }
    jmethodID Method(const char* name,const char* signature) {
        Attach();
        auto cls = env->GetObjectClass(storage); Checked();
        auto fn = env->GetMethodID(cls,name,signature);
        env->DeleteLocalRef(cls);
        Checked();
        return fn;
    }
    int MemoryMB() override {
        auto fn = Method("memoryMB","()I");
        int result = env->CallIntMethod(storage,fn);
        Checked();
        return result;
    }
    jobject Fetch(const std::wstring& name,const char* method,const char* signature,
                  const std::string* bytes = nullptr) {
        auto fn = Method(method,signature);
        auto path = Text(env,name); Checked();
        jbyteArray decoded = nullptr;
        if (bytes) {
            decoded = env->NewByteArray(jsize(bytes->size())); Checked();
            env->SetByteArrayRegion(decoded,0,jsize(bytes->size()),
                                    reinterpret_cast<const jbyte*>(bytes->data())); Checked();
        }
        auto result = bytes ? env->CallObjectMethod(storage,fn,path,decoded)
                            : env->CallObjectMethod(storage,fn,path);
        if (decoded) env->DeleteLocalRef(decoded);
        env->DeleteLocalRef(path);
        Checked();
        if (!result) throw std::runtime_error("NeoPic asset missing");
        return result;
    }
    std::vector<std::wstring> List(const std::wstring& base) override {
        auto array = static_cast<jobjectArray>(Fetch(base,"list","(Ljava/lang/String;)[Ljava/lang/String;"));
        std::vector<std::wstring> paths;
        auto count = env->GetArrayLength(array);
        for (jsize i = 0; i < count; ++i) {
            auto s = static_cast<jstring>(env->GetObjectArrayElement(array,i)); Checked();
            paths.push_back(Wide(env,s));
            env->DeleteLocalRef(s);
        }
        env->DeleteLocalRef(array);
        return paths;
    }
    NeoPicTextureHandle Image(const std::wstring& name,const std::string* bytes) override {
        auto array = static_cast<jintArray>(bytes
            ? Fetch(name,"decode","(Ljava/lang/String;[B)[I",bytes)
            : Fetch(name,"decode","(Ljava/lang/String;)[I"));
        jint dims[2];
        env->GetIntArrayRegion(array,0,2,dims); Checked();
        NeoPicTexture::Size size{dims[0],dims[1]};
        if (!NeoPicPixels::Valid(size) || env->GetArrayLength(array)-2 != size.width*size.height)
            throw std::runtime_error("Invalid ARGB bitmap");
        auto image = std::make_shared<NeoPicPixels>(size);
        env->GetIntArrayRegion(array,2,size.width*size.height,reinterpret_cast<jint*>(image->Data()));
        env->DeleteLocalRef(array); Checked();
        return image;
    }
    std::string Bytes(const std::wstring& name) override {
        auto bytes = static_cast<jbyteArray>(Fetch(name,"read","(Ljava/lang/String;)[B"));
        std::string text(env->GetArrayLength(bytes),0);
        env->GetByteArrayRegion(bytes,0,jsize(text.size()),reinterpret_cast<jbyte*>(text.data()));
        env->DeleteLocalRef(bytes); Checked();
        return text;
    }
};
}

#define NATIVE extern "C" JNIEXPORT
#define EXPORT(method) JNICALL Java__1DeLib_NeoPicNative_##method

NATIVE jlong EXPORT(open)(JNIEnv* e,jclass) {
    return Guard<jlong>(e,0,[] { const auto id = nextId++; apps.try_emplace(id); return id; });
}
NATIVE jlong EXPORT(create)(JNIEnv* e,jclass,jlong app,jstring name,jboolean lib,
                             jboolean keep,jboolean quality,jint anchor,jboolean clean,jint limit) {
    return Guard<jlong>(e,0,[&] {
        auto& owner = apps.at(app);
        auto* library = lib ? &owner.libraries.GetOrCreate(Wide(e,name),clean != 0,limit) : nullptr;
        const auto id = nextId++;
        auto& obj = owner.objects.try_emplace(id).first->second;
        if (library) obj.Bind(*library);
        obj.keepAngle = keep;
        obj.transform.resample = quality;
        obj.anchor = static_cast<HotSpotPos>(anchor);
        return id;
    });
}
NATIVE void EXPORT(close)(JNIEnv* e,jclass,jlong app,jlong id) {
    Guard(e,false,[&] {
        if (!id) apps.erase(app);
        else if (auto it = apps.find(app); it != apps.end()) it->second.objects.erase(id);
        return true;
    });
}
NATIVE void EXPORT(action)(JNIEnv* e,jclass,jlong app,jlong id,jobject storage,jint op,
                           jlong peer,jstring path,jdouble x,jdouble y,jdouble z,jstring key,jstring list) {
    Guard(e,false,[&] {
        Files assets(e,storage);
        apps.at(app).Action(assets,id,op,peer,Wide(e,path),x,y,z,Wide(e,key),Wide(e,list));
        return true;
    });
}
NATIVE jint EXPORT(eventStep)(JNIEnv* e,jclass,jlong app,jlong id,jboolean begin) {
    return Guard<jint>(e,-1,[&] { return Get(app,id).EventStep(begin); });
}
NATIVE jint EXPORT(coordinate)(JNIEnv* e,jclass,jlong app,jlong id,jint op,jint coord,
                               jboolean real,jint origin,jint extent) {
    return Guard<jint>(e,0,[&] { return Get(app,id).Coordinate(op,coord,real,origin,extent); });
}
NATIVE jint EXPORT(imageHandle)(JNIEnv* e,jclass,jlong app,jlong id,jobject storage,
                                jint op,jstring path,jstring key) {
    return Guard<jint>(e,0,[&] {
        Files assets(e,storage);
        return apps.at(app).Handle(assets,id,op,Wide(e,path),Wide(e,key));
    });
}
NATIVE jint EXPORT(publishList)(JNIEnv* e,jclass,jlong app,jstring list) {
    return Guard<jint>(e,0,[&] { return apps.at(app).PublishList(Wide(e,list)); });
}
NATIVE jint EXPORT(publishImage)(JNIEnv* e,jclass,jlong app,jint w,jint h,jintArray data) {
    return Guard<jint>(e,0,[&] {
        if (!data || !NeoPicPixels::Valid({w,h}) || e->GetArrayLength(data) != w*h) return 0;
        auto image = std::make_shared<NeoPicPixels>(NeoPicTexture::Size{w,h});
        e->GetIntArrayRegion(data,0,w*h,reinterpret_cast<jint*>(image->Data())); Check(e);
        return apps.at(app).Publish(image,true);
    });
}
NATIVE void EXPORT(releaseHandle)(JNIEnv* e,jclass,jlong app,jint handle) {
    Guard(e,false,[&] { apps.at(app).Release(handle); return true; });
}
NATIVE jintArray EXPORT(bitmap)(JNIEnv* e,jclass,jlong app,jlong id,jobject storage,
                               jint op,jstring path,jstring key,jint width,jint height) {
    return Guard<jintArray>(e,nullptr,[&]() -> jintArray {
        Files assets(e,storage);
        auto& owner = apps.at(app);
        neopic::Application::Bitmap data;
        if (op == 23) data.image = owner.Resolve(width);
        else data = owner.Output(assets,id,op,Wide(e,path),Wide(e,key),width,height);
        if (!data.image) return nullptr;
        const auto [w,h] = data.image->GetSize();
        jint header[] = {w,h,data.hotX,data.hotY};
        auto output = e->NewIntArray(4+w*h); Check(e);
        e->SetIntArrayRegion(output,0,4,header); Check(e);
        e->SetIntArrayRegion(output,4,w*h,reinterpret_cast<const jint*>(data.image->Data())); Check(e);
        return output;
    });
}
NATIVE jlong EXPORT(effectImage)(JNIEnv* e,jclass,jlong app,jlong id,jobject storage,jlong peer,
                                jint parameter,jstring path,jstring key,jintArray size) {
    return Guard<jlong>(e,0,[&]() -> jlong {
        if (!peer || !size || e->GetArrayLength(size) < 2) return 0;
        Files assets(e,storage);
        auto* image = Get(app,id).SetEffectImage(assets,&Get(app,peer),parameter,Wide(e,path),Wide(e,key));
        if (!image) return 0;
        auto [width,height] = image->GetSize();
        jint dimensions[] = {width,height};
        e->SetIntArrayRegion(size,0,2,dimensions); Check(e);
        return jlong(image->id);
    });
}
NATIVE void EXPORT(clearEffectImage)(JNIEnv* e,jclass,jlong app,jlong id,jint parameter) {
    Guard(e,false,[&] { Get(app,id).ClearEffectImage(parameter); return true; });
}
NATIVE jint EXPORT(tick)(JNIEnv* e,jclass,jlong app,jlong id,jobject storage) {
    return Guard<jint>(e,0,[&] { Files assets(e,storage); return Get(app,id).Tick(assets); });
}
NATIVE jlong EXPORT(frame)(JNIEnv* e,jclass,jlong app,jlong id,jint x,jint y,jint wx,jint wy,
                           jint rgba,jintArray geometry,jfloatArray scales) {
    return Guard<jlong>(e,0,[&]() -> jlong {
        jint info[13];
        jfloat values[3];
        auto token = Get(app,id).Frame(x,y,wx,wy,rgba,info,values);
        if (!token) return 0;
        e->SetIntArrayRegion(geometry,0,jsize(std::size(info)),info); Check(e);
        e->SetFloatArrayRegion(scales,0,jsize(std::size(values)),values); Check(e);
        return jlong(token);
    });
}
NATIVE jboolean EXPORT(upload)(JNIEnv* e,jclass,jlong app,jlong id,jlong token,
                               jobject buffer,jboolean premul) {
    return Guard<jboolean>(e,JNI_FALSE,[&]() -> jboolean {
        auto* image = Get(app,id).Pixels(token);
        if (!image || !buffer) return JNI_FALSE;
        const auto bytes = e->GetDirectBufferCapacity(buffer);
        if (bytes < 0) return JNI_FALSE;
        image->Upload(static_cast<std::uint8_t*>(e->GetDirectBufferAddress(buffer)),bytes,premul);
        return JNI_TRUE;
    });
}
NATIVE jboolean EXPORT(condition)(JNIEnv* e,jclass,jlong app,jlong id,jint op,jstring path) {
    return Guard<jboolean>(e,JNI_FALSE,[&]() -> bool {
        return Get(app,id).Condition(op,Wide(e,path));
    });
}
NATIVE jdouble EXPORT(number)(JNIEnv* e,jclass,jlong app,jlong id,jint op) {
    return Guard<jdouble>(e,0,[&]() -> double {
        return apps.at(app).Number(id,op);
    });
}
NATIVE jstring EXPORT(text)(JNIEnv* e,jclass,jlong app,jlong id,jint op) {
    return Guard<jstring>(e,nullptr,[&] {
        return Text(e,Get(app,id).Text(op));
    });
}
