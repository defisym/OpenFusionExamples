// A real GLES 3 context, with no Fusion or platform font APIs.
#include <cstdint>
#define EGL_NO_PLATFORM_SPECIFIC_TYPES
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include "NeoStrCore.h"
#include "NeoStrRendererOpenType.h"
#include "NeoStrGLES3.h"
#include <cstdio>
#include <cstdlib>

#define Check(test) do { if (!(test)) { std::fprintf(stderr, "GLES test failed at line %d\n", __LINE__); std::abort(); } } while (0)

struct Surface : NeoStrAdapter, NeoStrFrameSink<NeoStrHarfBuzzBatch> {
    NeoStrGLES3 gl;
    GLuint texture = 0, fbo = 0;
    int width = 0, height = 0;
    bool changed = false;
    bool direct = false, premultiplied = true;
    std::uint32_t ResolveIcon(ControlParams&) override { return 0; }
    void DrawIcon(std::uint32_t, int, int, int, bool) override {}
    void Finish() override {}

    Surface() {
        glGenFramebuffers(1, &fbo);
        glGenTextures(1, &texture);
    }
    ~Surface() {
        glDeleteTextures(1, &texture);
        glDeleteFramebuffers(1, &fbo);
    }
    bool Submit(NeoStrHarfBuzzBatch& frame) override {
        changed = frame.changed;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        if (width != frame.width || height != frame.height) {
            width = frame.width;
            height = frame.height;
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        }
        glViewport(4, 3, 2, 1);
        glActiveTexture(GL_TEXTURE3);
        glDisable(GL_BLEND);
        glEnable(GL_SCISSOR_TEST);
        glScissor(0, 0, 1, 1);
        glColorMask(GL_FALSE, GL_FALSE, GL_TRUE, GL_FALSE);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 3);
        if (direct) glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
        if (!(direct ? gl.SubmitToTexture(frame, texture, premultiplied) : gl.Submit(frame))) {
            std::fprintf(stderr, "%s\n", gl.Error().c_str());
            return false;
        }
        GLint read = 0, draw = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        Check(GLuint(read) == fbo && GLuint(draw) == (direct ? 0 : fbo));
        GLint viewport[4]{}, unit = 0, skip = 0;
        GLboolean mask[4]{};
        glGetIntegerv(GL_VIEWPORT, viewport);
        glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
        glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skip);
        glGetBooleanv(GL_COLOR_WRITEMASK, mask);
        Check(glIsEnabled(GL_SCISSOR_TEST) && !glIsEnabled(GL_BLEND));
        Check(viewport[0] == 4 && viewport[3] == 1 && unit == GL_TEXTURE3 && skip == 3);
        Check(!mask[0] && !mask[1] && mask[2] && !mask[3]);
        glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        return glGetError() == GL_NO_ERROR;
    }
    int Ink(int alpha) const {
        std::vector<unsigned char> pixels(width * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        Check(glGetError() == GL_NO_ERROR);
        int ink = 0, edges = 0, peak = 0;
        for (size_t i = 0; i < pixels.size(); i += 4) {
            int a = pixels[i + 3];
            const auto rgb = premultiplied || !a ? a : 255;
            Check(pixels[i] == rgb && pixels[i + 1] == rgb && pixels[i + 2] == rgb);
            peak = (std::max)(peak, a);
            ink += a != 0;
            edges += a > 0 && a < alpha;
        }
        Check(peak == alpha && (!alpha || edges > 0));
        return ink;
    }
};

static void Run(const char* path) {
    Surface surface;
    NeoStrRendererOpenType renderer(surface);
    auto* font = hb_blob_create_from_file_or_fail(path);
    Check(font && renderer.AddFont(U"Body", font));
    hb_blob_destroy(font);
    renderer.SetAnimating(true);
    WordBreakHandler words;
    NeoStrCore text(renderer, surface, words, {U"Body", -40}, 0x80ffffff, 0);
    NeoStrRect rect{0, 0, 800, 128};
    NeoStrCore::RenderOptions options;
    text.GetFormat(U"月光 かな Aa");
    text.CalculateRange(&rect);
    Check(text.RenderPerChar(&rect, options) && surface.changed);
    const auto initial = surface.Ink(128);
    Check(initial > 500 && text.RenderPerChar(&rect, options) && !surface.changed);
    Check(surface.Ink(128) == initial);
    surface.direct = true;
    Check(text.RenderPerChar(&rect, options) && surface.Ink(128) == initial);
    surface.premultiplied = false;
    Check(text.RenderPerChar(&rect, options) && surface.Ink(128) == initial);
    surface.gl.Release();
    Check(text.RenderPerChar(&rect, options) && surface.Ink(128) == initial);
    options.visibleRatio = 0;
    Check(text.RenderPerChar(&rect, options) && surface.Ink(0) == 0);
    options.visibleRatio = 1;
    text.GetFormat(U"[C=255,255,255,255][U]月光[/U][StrikeOut]文字");
    text.CalculateRange(&rect);
    Check(text.RenderPerChar(&rect, options) && surface.Ink(255) > 200);
    text.GetFormat(U"春夏秋冬花鳥風月東西南北天地人星空海山河空水火木金土日月");
    text.CalculateRange(&rect);
    Check(text.RenderPerChar(&rect, options) && surface.Ink(128) > initial);
    surface.premultiplied = true;
    Check(text.RenderPerChar(&rect, options) && surface.Ink(128) > initial);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    NeoStrHarfBuzzBatch empty;
    empty.Begin(8, 8);
    Check(!surface.gl.Submit(empty));
    Check(!surface.gl.SubmitToTexture(empty, 0, true));
}

int main(int argc, char** argv) {
    Check(argc == 2);
    auto display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    Check(eglInitialize(display, nullptr, nullptr));
    const EGLint attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
        EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig config{};
    EGLint count = 0;
    Check(eglChooseConfig(display, attributes, &config, 1, &count) && count);
    const EGLint size[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    auto surface = eglCreatePbufferSurface(display, config, size);
    auto context = eglCreateContext(display, config, EGL_NO_CONTEXT, version);
    Check(eglMakeCurrent(display, surface, surface, context));
    Run(argv[1]);
    Check(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    eglDestroyContext(display, context);
    eglDestroySurface(display, surface);
    eglTerminate(display);
    std::puts("GLES 3 offscreen text, coverage, state and recovery passed");
}
