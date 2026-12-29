#include "NeoPicRuntime.h"
#include <jni.h>
#ifdef __ANDROID__
#include <android/bitmap.h>
#endif

namespace {
// Entry points synchronize on NeoPicNative.class. Only the preload reader
// owns a global storage reference. Its worker acquires its own JNIEnv.
jlong nextId = 1;
struct JavaFailure {};
void Check(JNIEnv* e) { if (e->ExceptionCheck()) throw JavaFailure{}; }

// Capture resources are tied to the native image ID, not a display object.
// This keeps library entries, aliases and callbacks alive across slot changes.
struct Capture {
    std::weak_ptr<NeoPicPixels> pixels;
    jobject snapshot = nullptr;
    bool ready = false;
};
struct AndroidApplication : neopic::Application {
    std::map<std::uint64_t,Capture> captures;

    void Collect(JNIEnv* env, bool all = false) {
        for (auto it = captures.begin(); it != captures.end();) {
            if (!all && !it->second.pixels.expired()) { ++it; continue; }
            auto snapshot = it->second.snapshot;
            auto cls = env->GetObjectClass(snapshot);
            auto close = env->GetMethodID(cls, "close", "()V");
            if (close) env->CallVoidMethod(snapshot, close);
            env->DeleteLocalRef(cls);
            env->DeleteGlobalRef(snapshot);
            it = captures.erase(it);
            Check(env);
        }
    }

    // The existing raster ABI reserves an ARGB buffer even for a texture.
    // Fill it only when a consumer actually needs pixels, then reuse that copy.
    void Read(JNIEnv* env, const NeoPicPixels* image) {
        if (!image || captures.empty()) return;
        auto it = captures.find(image->id);
        if (it == captures.end() || it->second.ready) return;
        auto& capture = it->second;
        auto target = capture.pixels.lock();
        if (!target) throw std::runtime_error("Expired capture");
        auto cls = env->GetObjectClass(capture.snapshot);
        auto read = env->GetMethodID(cls, "readPixels", "()[I");
        env->DeleteLocalRef(cls);
        Check(env);
        auto data = static_cast<jintArray>(env->CallObjectMethod(capture.snapshot, read));
        Check(env);
        const auto [width,height] = target->GetSize();
        if (!data || env->GetArrayLength(data) != width * height)
            throw std::runtime_error("Invalid capture pixels");
        env->GetIntArrayRegion(data, 0, width * height, reinterpret_cast<jint*>(target->Data()));
        env->DeleteLocalRef(data);
        Check(env);
        capture.ready = true;
    }

    void ReadSource(JNIEnv* env, neopic::Object& object, const std::wstring& path) {
        if (captures.empty()) return;
        if (!object.library) {
            Read(env, dynamic_cast<const NeoPicPixels*>(object.picture.Original().get()));
            return;
        }
        auto name = path;
        std::replace(name.begin(),name.end(),L'\\',L'/');
        auto entry = object.library->entries.find(name);
        if (entry != object.library->entries.end())
            Read(env, dynamic_cast<const NeoPicPixels*>(entry->second.Base().get()));
    }

    void ReadTiles(JNIEnv* env, const neopic::Object& object) {
        if (!object.slice || !object.tiles.library || captures.empty()) return;
        for (const auto& item : object.tiles.library->entries)
            Read(env, dynamic_cast<const NeoPicPixels*>(item.second.Base().get()));
    }

    void ReadAll(JNIEnv* env) {
        for (auto& pair : captures)
            if (auto image = pair.second.pixels.lock()) Read(env, image.get());
    }
};
std::map<jlong,AndroidApplication> apps;
neopic::Object& Get(jlong app,jlong id) { return apps.at(app).objects.at(id); }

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

#ifdef __ANDROID__
// Pin for this conversion only. Published handles must survive Bitmap.recycle().
std::shared_ptr<NeoPicPixels> ReadBitmap(JNIEnv* env, jobject bitmap, jint mode) {
    AndroidBitmapInfo info{};
    if (!mode || AndroidBitmap_getInfo(env,bitmap,&info) != ANDROID_BITMAP_RESULT_SUCCESS ||
        info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || info.stride % 4 ||
        info.width > 32768 || info.height > 32768) return {};
    const NeoPicTexture::Size size{int(info.width),int(info.height)};
    if (!NeoPicPixels::Valid(size) || info.stride < info.width*4 || info.stride > INT32_MAX/info.height)
        return {};
    auto result = std::make_shared<NeoPicPixels>(size);
    void* data = nullptr;
    if (AndroidBitmap_lockPixels(env,bitmap,&data) != ANDROID_BITMAP_RESULT_SUCCESS) return {};
    struct Unlock {
        JNIEnv* env;
        jobject bitmap;
        ~Unlock() { AndroidBitmap_unlockPixels(env,bitmap); }
    } unlock{env,bitmap};
    if (!data || reinterpret_cast<std::uintptr_t>(data) % alignof(std::uint32_t)) return {};
    ofe::graphics::PixelView rgba(static_cast<const std::uint32_t*>(data),size,info.stride);
    if (!ofe::graphics::Raster::ImportRgba(rgba,*result,mode == 2,mode == 1)) return {};
    return result;
}
#endif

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
#ifdef __ANDROID__
        auto bitmap = bytes ? Fetch(name,"decodeBitmap","(Ljava/lang/String;[B)Landroid/graphics/Bitmap;",bytes)
                            : Fetch(name,"decodeBitmap","(Ljava/lang/String;)Landroid/graphics/Bitmap;");
        auto drop = [&](jobject obj) { env->DeleteLocalRef(obj); };
        std::unique_ptr<_jobject,decltype(drop)> ref(bitmap,drop);
        auto modeFn = Method("bitmapMode","(Landroid/graphics/Bitmap;)I");
        jint mode = env->CallIntMethod(storage,modeFn,bitmap); Checked();
        auto result = ReadBitmap(env,bitmap,mode); Checked();
        jintArray array = nullptr;
        if (!result) {
            auto pixels = Method("bitmapPixels","(Landroid/graphics/Bitmap;)[I");
            array = static_cast<jintArray>(env->CallObjectMethod(storage,pixels,bitmap)); Checked();
        }
        auto cls = env->GetObjectClass(bitmap); Checked();
        auto recycle = env->GetMethodID(cls,"recycle","()V");
        env->DeleteLocalRef(cls); Checked();
        env->CallVoidMethod(bitmap,recycle); Checked();
        if (result) return result;
#else
        auto array = static_cast<jintArray>(bytes
            ? Fetch(name,"decode","(Ljava/lang/String;[B)[I",bytes)
            : Fetch(name,"decode","(Ljava/lang/String;)[I"));
#endif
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
        if (auto it = apps.find(app); it != apps.end()) {
            if (id) it->second.objects.erase(id);
            it->second.Collect(e,!id);
            if (!id) apps.erase(it);
        }
        return true;
    });
}
NATIVE void EXPORT(action)(JNIEnv* e,jclass,jlong app,jlong id,jobject storage,jint op,
                           jlong peer,jstring path,jdouble x,jdouble y,jdouble z,jstring key,jstring list) {
    Guard(e,false,[&] {
        Files assets(e,storage);
        auto& owner = apps.at(app);
        auto file = Wide(e,path);
        // Pixel comparison, perspective, offset, blur, mosaic and alpha editing.
        switch (op) {
        case 45: owner.ReadTiles(e,owner.objects.at(id)); break;
        case 4: case 15: case 16: case 24: case 28: case 32:
            owner.ReadSource(e,owner.objects.at(id),file);
            break;
        }
        owner.Action(assets,id,op,peer,file,x,y,z,Wide(e,key),Wide(e,list));
        owner.Collect(e);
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
        auto& owner = apps.at(app);
        auto& object = owner.objects.at(id);
        if (op == 11 && object.NeedsMirror()) owner.ReadSource(e,object,{});
        return owner.Handle(assets,id,op,Wide(e,path),Wide(e,key));
    });
}
NATIVE jint EXPORT(publishList)(JNIEnv* e,jclass,jlong app,jstring list) {
    return Guard<jint>(e,0,[&] { return apps.at(app).PublishList(Wide(e,list)); });
}
NATIVE void EXPORT(capture)(JNIEnv* e,jclass,jlong app,jlong id,jint w,jint h,jobject snapshot) {
    Guard(e,false,[&] {
        auto& owner = apps.at(app);
        auto& object = owner.objects.at(id);
        if (!snapshot) throw std::invalid_argument("Missing capture texture");
        auto image = std::make_shared<NeoPicPixels>(NeoPicTexture::Size{w,h});
        auto& entry = owner.captures[image->id];
        entry.pixels = image;
        entry.snapshot = e->NewGlobalRef(snapshot);
        if (!entry.snapshot) { owner.captures.erase(image->id); Check(e); return false; }
        try {
            object.Import(image,L"_TempCapture");
        } catch (...) {
            e->DeleteGlobalRef(entry.snapshot);
            owner.captures.erase(image->id);
            throw;
        }
        owner.Collect(e);
        return true;
    });
}
NATIVE jobject EXPORT(snapshot)(JNIEnv* e,jclass,jlong app,jlong id,jlong token) {
    return Guard<jobject>(e,nullptr,[&]() -> jobject {
        auto& owner = apps.at(app);
        auto it = owner.captures.find(token);
        if (it == owner.captures.end() || !Get(app,id).Pixels(token)) return nullptr;
        return e->NewLocalRef(it->second.snapshot);
    });
}
NATIVE void EXPORT(preserveCaptures)(JNIEnv* e,jclass,jlong app) {
    Guard(e,false,[&] { apps.at(app).ReadAll(e); return true; });
}
#ifdef __ANDROID__
NATIVE jint EXPORT(publishBitmap)(JNIEnv* e,jclass,jlong app,jobject bitmap,jint mode) {
    return Guard<jint>(e,0,[&] {
        auto image = ReadBitmap(e,bitmap,mode);
        Check(e);
        return image ? apps.at(app).Publish(image,true) : 0;
    });
}
#endif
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
        else {
            auto file = Wide(e,path);
            owner.ReadSource(e,owner.objects.at(id),file);
            data = owner.Output(assets,id,op,file,Wide(e,key),width,height);
        }
        owner.Read(e,data.image.get());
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
    return Guard<jint>(e,0,[&] {
        Files assets(e,storage);
        auto& object = Get(app,id);
        apps.at(app).ReadTiles(e,object);
        return object.Tick(assets);
    });
}
NATIVE jlong EXPORT(frame)(JNIEnv* e,jclass,jlong app,jlong id,jint x,jint y,jint wx,jint wy,
                           jint rgba,jintArray geometry,jfloatArray scales) {
    return Guard<jlong>(e,0,[&]() -> jlong {
        if (!geometry || !scales || e->GetArrayLength(geometry) < 13 || e->GetArrayLength(scales) < 3)
            return 0;
        // Old adapters pass 13 fields and need the software variant.
        const bool nativeFlip = e->GetArrayLength(geometry) >= 14;
        jint info[14]{};
        jfloat values[3];
        auto& object = Get(app,id);
        if (!nativeFlip && (object.transform.scaleX < 0 || object.transform.scaleY < 0))
            apps.at(app).ReadSource(e,object,{});
        auto token = object.Frame(x,y,wx,wy,rgba,info,values,nativeFlip ? &info[13] : nullptr);
        if (!token) return 0;
        e->SetIntArrayRegion(geometry,0,nativeFlip ? 14 : 13,info); Check(e);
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
        apps.at(app).Read(e,image);
        image->Upload(static_cast<std::uint8_t*>(e->GetDirectBufferAddress(buffer)),bytes,premul);
        return JNI_TRUE;
    });
}
NATIVE jboolean EXPORT(condition)(JNIEnv* e,jclass,jlong app,jlong id,jint op,jstring path) {
    return Guard<jboolean>(e,JNI_FALSE,[&]() -> bool {
        if (op == 3) apps.at(app).ReadSource(e,Get(app,id),{});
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
