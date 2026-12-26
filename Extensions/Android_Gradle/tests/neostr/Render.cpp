#include <jni.h>
#include <cstdio>
#include "NeoStrCore.h"
#include "NeoStrRendererOpenType.h"
#include "NeoStrGLES3.h"
#include "UnicodeConversion.h"

// One synchronous call on the GL thread. The fixture uses one native icon.
// The production extension's ACE dispatch and event loop are not needed here.
namespace {
    struct Target : NeoStrFrameSink<NeoStrHarfBuzzBatch>, NeoStrAdapter {
        JNIEnv* env;
        jobject texture;
        jmethodID prepare;
        bool premultiplied;
        NeoStrGLES3 gl;
        int icon[3]{};

        Target(JNIEnv* env, jobject texture, jmethodID prepare, bool premultiplied)
            : env(env), texture(texture), prepare(prepare), premultiplied(premultiplied) {}

        bool Submit(NeoStrHarfBuzzBatch& frame) override {
            const auto id = env->CallIntMethod(texture, prepare, frame.width, frame.height);
            return !env->ExceptionCheck() && id > 0 && gl.SubmitToTexture(frame, id, premultiplied);
        }

        std::uint32_t ResolveIcon(ControlParams&) override { return 1; }
        void DrawIcon(std::uint32_t, int x, int y, int size, bool) override {
            icon[0] = x;
            icon[1] = y;
            icon[2] = size;
        }
        void Finish() override {}
    };
}

extern "C" JNIEXPORT jboolean JNICALL Java_Probe_draw(JNIEnv* env, jclass, jobject texture,
    jboolean premultiplied, jstring source, jint width, jintArray icon) {
    try {
        const auto cls = env->GetObjectClass(texture);
        if (!cls) return false;
        const auto prepare = env->GetMethodID(cls, "prepare", "(II)I");
        if (!prepare) return false;
        Target target(env, texture, prepare, premultiplied);
        NeoStrRendererOpenType renderer(target);
        auto* blob = hb_blob_create_from_file_or_fail("/system/fonts/NotoSansCJK-Regular.ttc");
        const auto ok = blob && renderer.AddFont(U"Body", blob);
        if (blob) hb_blob_destroy(blob);
        if (!ok) return false;
        const auto length = env->GetStringLength(source);
        std::u16string units(length, 0);
        env->GetStringRegion(source, 0, length, reinterpret_cast<jchar*>(units.data()));
        if (env->ExceptionCheck()) return false;
        WordBreakHandler words;
        NeoStrCore text(renderer, target, words, {U"Body", -42}, 0xffffffff, 0);
        text.SetBorderOffset(4, 6);
        text.SetSpace(4, 1);
        text.GetFormat(to_utf32_string(std::u16string_view(units)));
        const NeoStrRect box{0, 0, width, 220};
        text.CalculateRange(&box);
        NeoStrCore::RenderOptions options;
        if (!text.RenderPerChar(&box, options)) {
            std::fprintf(stderr, "NeoStr submission failed: %s\n", target.gl.Error().c_str());
            return false;
        }
        if (env->GetArrayLength(icon) < 3) return false;
        env->SetIntArrayRegion(icon, 0, 3, target.icon);
        return !env->ExceptionCheck();
    } catch (...) {
        return false;
    }
}
