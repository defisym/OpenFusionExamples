// Run as a host test with the shared Encryption runtime, OpenType and GLES 3.
// No GL calls are required for layout, events or formatted expressions.
#include "NeoStrRuntime.h"
#include <cassert>
#include <cstring>
#include <string>
#include <cstdio>
#include <vector>
#define EGL_NO_PLATFORM_SPECIFIC_TYPES
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#ifdef NDEBUG
#error Tests require assertions
#endif

static NeoStrString16 str(std::u16string_view value) {
    return {reinterpret_cast<const uint16_t*>(value.data()), uint32_t(value.size())};
}
struct Test {
    NeoStrInstance* object = nullptr;
    std::u16string output;
    int events[3]{};
    bool destroyOnEvent = false;
    int submitted = 0, blits = 0, icons = 0;
    GLuint glyphs = 0;
    NeoStrHost host{this, event, nullptr, prepare, blit, string};

    static uint32_t prepare(void* data, int32_t w, int32_t h) {
        auto& t = *static_cast<Test*>(data);
        ++t.submitted;
        if (!t.glyphs) glGenTextures(1, &t.glyphs);
        glBindTexture(GL_TEXTURE_2D, t.glyphs);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        return t.glyphs;
    }
    static void blit(void* data, int32_t id, int32_t, int32_t, int32_t w, int32_t h, int32_t) {
        auto& t = *static_cast<Test*>(data);
        if (id >= 0) {
            assert(id == 32 && w == h && w > 0 && t.blits > t.icons);
            ++t.icons;
            return;
        }
        ++t.blits;
        GLuint fbo = 0;
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.glyphs, 0);
        assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        std::vector<uint8_t> pixels(size_t(w) * h * 4);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        int covered = 0, edge = 0;
        for (size_t i = 3; i < pixels.size(); i += 4) {
            if (pixels[i]) ++covered;
            if (pixels[i] && pixels[i] < 255) ++edge;
        }
        assert(covered > 30 && edge > 0 && glGetError() == GL_NO_ERROR);
        glDeleteFramebuffers(1, &fbo);
    }
    static void string(void* data, NeoStrString16 text) {
        auto& out = static_cast<Test*>(data)->output;
        out.resize(text.size);
        if (text.size) std::memcpy(out.data(), text.data, text.size * 2);
    }
    static void event(void* data, int32_t code) {
        auto& test = *static_cast<Test*>(data);
        ++test.events[code];
        if (test.destroyOnEvent) {
            NeoStr_Destroy(test.object);
            test.object = nullptr;
            return;
        }
        if (!code) {
            assert(test.call(NS_EXPRESSION,28)==1);
            test.call(NS_ACTION,19,7,32,1);
        } else {
            assert(test.call(NS_EXPRESSION,38)==1);
            test.call(NS_EXPRESSION,39);
            assert(test.output==u"ok");
            assert(test.call(NS_CONDITION,code,0,0,0,u"name"));
        }
    }
    double call(int op, int id, double a=0, double b=0, double c=0, std::u16string_view text={}) {
        NeoStrArgs args{{a,b,c},{str(text),{}}};
        return NeoStr_Call(object,&host,op,id,&args);
    }
};
int main(int argc,char** argv) {
    assert(argc==2);
    uint8_t data[228]{};
    data[1]=3; data[2]=220; data[4]=12; data[5]=34; data[6]=56;
    data[12]=42; data[40]='A'; data[132]=4; data[134]=6; data[140]=4;
    data[162]=128; data[163]=63; data[168]=7; data[174]=4;
    auto app=NeoStr_CreateApp();
    assert(app && !NeoStr_Create(app,data,227,{}));
    Test t;
    t.object=NeoStr_Create(app,data,228,str(u"first"));
    assert(t.object && NeoStr_Font(t.object,&t.host,argv[1],nullptr,0,{},-1));
    assert(NeoStr_Font(t.object,&t.host,argv[1],nullptr,0,{},0) && !t.output.empty());
    NeoStrView v{};
    assert(NeoStr_View(t.object,&v) && v.hotX==384 && v.hotY==110 && v.rgb==0x0c2238);
    t.call(NS_ACTION,34,0,0,0,u"Title=[B]");
    t.call(NS_EXPRESSION,24,-1,0,0,u"[Title]test[/Title]");
    assert(t.output==u"test");
    t.call(NS_EXPRESSION,31,1,-1,0,u"[B]\U00020000x");
    assert(t.output==u"[B]\U00020000");
    t.call(NS_ACTION,18,42,0,0,u"icon");
    t.call(NS_ACTION,1,0,0,0,u"[Tag=name,ok][B]A\U00020000[/B][ICon=1]月光");
    t.call(NS_ACTION,23);
    assert(t.events[0]==1 && t.events[1]==1 && t.events[2]==1);
    assert(t.call(NS_EXPRESSION,28)==-1 && t.call(NS_EXPRESSION,38)==-1);
    assert(t.call(NS_EXPRESSION,5)>30);
    assert(t.call(NS_EXPRESSION,17,1)==t.call(NS_EXPRESSION,17,2));
    auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    assert(eglInitialize(display, nullptr, nullptr));
    const EGLint attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
        EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig config{};
    EGLint count = 0;
    assert(eglChooseConfig(display, attributes, &config, 1, &count) && count);
    const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    auto surface = eglCreatePbufferSurface(display, config, size);
    auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    assert(eglMakeCurrent(display, surface, surface, context));
    assert(t.submitted == 0);
    t.call(NS_DISPLAY,0);
    t.call(NS_DISPLAY,0);
    assert(t.submitted == 1 && t.blits == 2 && t.icons == 2);
    t.call(NS_RELEASE,0);
    t.call(NS_DISPLAY,1);
    assert(t.submitted == 2 && t.blits == 3 && t.icons == 3);
    t.call(NS_RELEASE,0);
    glDeleteTextures(1, &t.glyphs);
    assert(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);
    const double x=t.call(NS_EXPRESSION,17,3);
    t.call(NS_ACTION,33,0.125,0);
    assert(t.call(NS_EXPRESSION,17,3)==x-97 && t.events[1]==1);
    t.call(NS_ACTION,27,0,0,0,u"{} {}");
    t.call(NS_ACTION,28,0,0,0,u"値");
    t.call(NS_ACTION,29,1.25,0,0,u"{:.2f}");
    t.call(NS_EXPRESSION,37);
    assert(t.output==u"値 1.25");
    // Rotated/scaled trigger coordinates are relative to the object hotspot.
    t.call(NS_ACTION,32);
    t.call(NS_ACTION,8,9,5,6);
    t.call(NS_ACTION,9,2,3);
    t.call(NS_ACTION,11,90);
    t.call(NS_ACTION,1,0,0,0,u"[Trigger=go,\U00020000]AB[/Trigger]");
    const auto px=t.call(NS_EXPRESSION,17,0)+3-5;
    const auto py=t.call(NS_EXPRESSION,18,0)+3-6;
    assert(t.call(NS_CONDITION,3,3*py,-2*px,0,u"go"));
    t.call(NS_EXPRESSION,43);
    assert(t.output==u"go");
    t.call(NS_EXPRESSION,44);
    assert(t.output==u"\U00020000");
    assert(!t.call(NS_CONDITION,3,3*py,-2*px,0,u"wrong"));
    t.call(NS_EXPRESSION,44);
    assert(t.output.empty());
    t.call(NS_SET_FONT,0,-35,700,7,u"test");
    t.call(NS_SET_COLOR,0x102030);
    assert(NeoStr_View(t.object,&v) && v.fontHeight==-35 && v.weight==700
        && v.decoration==7 && v.rgb==0x102030);
    t.call(NS_FACE,0);
    assert(t.output==u"test");
    // A generated Fusion event is allowed to destroy its own runtime object.
    t.destroyOnEvent=true;
    t.call(NS_ACTION,1,0,0,0,u"[Tag=name,ok]x");
    t.call(NS_ACTION,23);
    assert(!t.object && t.events[2]==1);
    t.object=NeoStr_Create(app,data,228,str(u"reuse"));
    NeoStr_DestroyApp(app);
    assert(t.call(NS_EXPRESSION,5)>0);
    NeoStr_Destroy(t.object);
    std::puts("NeoStr runtime ABI passed");
}
