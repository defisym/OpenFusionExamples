#include "NeoStrGLES3.h"
#include "NeoStrHarfBuzzBatch.h"
#if defined(__APPLE__)
#include <OpenGLES/ES3/gl.h>
#else
#include <GLES3/gl3.h>
#endif

namespace {
    using Vertex = NeoStrHarfBuzzBatch::Vertex;

    constexpr char preamble[] = R"(#version 300 es
precision highp float;
precision highp int;
#define HB_GPU_ATLAS_2D 1
)";
    constexpr char vertex[] = R"(
layout(location=0) in vec2 position;
layout(location=1) in vec2 coord;
layout(location=2) in vec2 normal;
layout(location=3) in float units;
layout(location=4) in uint offset;
layout(location=5) in uint tint;
uniform vec2 viewport;
out vec2 uv;
flat out uint glyph;
flat out vec4 color;
void main() {
    mat4 m = mat4(2./viewport.x,0,0,0, 0,-2./viewport.y,0,0, 0,0,1,0, -1,1,0,1);
    vec2 pos = position, tex = coord;
    hb_gpu_dilate(pos, tex, normal, vec4(units,0,0,-units), m, viewport);
    gl_Position = m * vec4(pos,0,1);
    uv = tex;
    glyph = offset;
    color = vec4((tint>>16u)&255u, (tint>>8u)&255u, tint&255u, tint>>24u) / 255.;
}
)";
    constexpr char fragment[] = R"(
in vec2 uv;
flat in uint glyph;
flat in vec4 color;
out vec4 result;
void main() {
    float alpha = hb_gpu_draw(uv, glyph) * color.a;
    result = vec4(color.rgb * alpha, alpha);
}
)";

    GLint Integer(GLenum name) {
        GLint value = 0;
        glGetIntegerv(name, &value);
        return value;
    }

    // Preserve the host's vertex input, sampler, blending and clipping. In
    // particular, an inherited pixel unpack buffer would turn CPU pointers
    // into byte offsets in that buffer.
    struct State {
        GLint program = Integer(GL_CURRENT_PROGRAM), vao = Integer(GL_VERTEX_ARRAY_BINDING);
        GLint buffer = Integer(GL_ARRAY_BUFFER_BINDING), active = Integer(GL_ACTIVE_TEXTURE);
        GLint unpack = Integer(GL_PIXEL_UNPACK_BUFFER_BINDING);
        GLint rowLength = Integer(GL_UNPACK_ROW_LENGTH), rows = Integer(GL_UNPACK_SKIP_ROWS);
        GLint pixels = Integer(GL_UNPACK_SKIP_PIXELS);
        GLint src = Integer(GL_BLEND_SRC_RGB), dst = Integer(GL_BLEND_DST_RGB);
        GLint srcA = Integer(GL_BLEND_SRC_ALPHA), dstA = Integer(GL_BLEND_DST_ALPHA);
        GLint eq = Integer(GL_BLEND_EQUATION_RGB), eqA = Integer(GL_BLEND_EQUATION_ALPHA);
        GLint texture, sampler, viewport[4];
        GLboolean mask[4];
        static constexpr GLenum caps[] = {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_CULL_FACE,
            GL_SCISSOR_TEST, GL_DITHER, GL_RASTERIZER_DISCARD, GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE};
        GLboolean enabled[std::size(caps)];

        State() {
            glGetIntegerv(GL_VIEWPORT, viewport);
            glGetBooleanv(GL_COLOR_WRITEMASK, mask);
            glActiveTexture(GL_TEXTURE0);
            texture = Integer(GL_TEXTURE_BINDING_2D);
            sampler = Integer(GL_SAMPLER_BINDING);
            glBindSampler(0, 0);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
            glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
            for (size_t i = 0; i < std::size(caps); ++i) {
                enabled[i] = glIsEnabled(caps[i]);
                if (caps[i] == GL_BLEND) glEnable(caps[i]);
                else glDisable(caps[i]);
            }
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        }

        ~State() {
            glUseProgram(program);
            glBindVertexArray(vao);
            glBindBuffer(GL_ARRAY_BUFFER, buffer);
            glBindTexture(GL_TEXTURE_2D, texture);
            glBindSampler(0, sampler);
            glActiveTexture(active);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, rowLength);
            glPixelStorei(GL_UNPACK_SKIP_ROWS, rows);
            glPixelStorei(GL_UNPACK_SKIP_PIXELS, pixels);
            glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            glColorMask(mask[0], mask[1], mask[2], mask[3]);
            glBlendEquationSeparate(eq, eqA);
            glBlendFuncSeparate(src, dst, srcA, dstA);
            for (size_t i = 0; i < std::size(caps); ++i) {
                if (enabled[i]) glEnable(caps[i]);
                else glDisable(caps[i]);
            }
        }
    };
}

NeoStrGLES3::~NeoStrGLES3() { Release(); }

void NeoStrGLES3::ContextLost() {
    program = vao = buffer = texture = 0;
    curveWidth = 0;
}

void NeoStrGLES3::Release() {
    if (program) glDeleteProgram(program);
    if (vao) glDeleteVertexArrays(1, &vao);
    if (buffer) glDeleteBuffers(1, &buffer);
    if (texture) glDeleteTextures(1, &texture);
    ContextLost();
}

unsigned NeoStrGLES3::Compile(unsigned stage) {
    const bool vs = stage == GL_VERTEX_SHADER;
    const auto kind = vs ? HB_GPU_SHADER_STAGE_VERTEX : HB_GPU_SHADER_STAGE_FRAGMENT;
    const char* common = hb_gpu_shader_source(kind, HB_GPU_SHADER_LANG_GLSL);
    const char* draw = hb_gpu_draw_shader_source(kind, HB_GPU_SHADER_LANG_GLSL);
    if (!common || (!vs && !draw)) {
        error = "HarfBuzz GLSL sources unavailable";
        return 0;
    }
    const char* parts[] = {preamble, common, "\n", draw ? draw : "", vs ? vertex : fragment};
    const GLuint shader = glCreateShader(stage);
    if (!shader) return 0;
    glShaderSource(shader, GLsizei(std::size(parts)), parts, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok) return shader;
    char log[2048]{};
    glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
    error = log;
    glDeleteShader(shader);
    return 0;
}

bool NeoStrGLES3::Initialize() {
    program = glCreateProgram();
    if (!program) return false;
    for (auto stage : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        const auto shader = Compile(stage);
        if (!shader) return false;
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048]{};
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        error = log;
        return false;
    }
    glUseProgram(program);
    sizeLocation = glGetUniformLocation(program, "viewport");
    widthLocation = glGetUniformLocation(program, "hb_gpu_atlas_width");
    const auto atlas = glGetUniformLocation(program, "hb_gpu_atlas");
    if (sizeLocation < 0 || widthLocation < 0 || atlas < 0) return false;
    glUniform1i(atlas, 0);

    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &buffer);
    glGenTextures(1, &texture);
    if (!vao || !buffer || !texture) return false;
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    auto field = [](GLuint index, int count, size_t offset) {
        glEnableVertexAttribArray(index);
        const auto ptr = reinterpret_cast<const void*>(offset);
        if (index < 4) glVertexAttribPointer(index, count, GL_FLOAT, GL_FALSE, sizeof(Vertex), ptr);
        else glVertexAttribIPointer(index, count, GL_UNSIGNED_INT, sizeof(Vertex), ptr);
    };
    field(0, 2, offsetof(Vertex, x));
    field(1, 2, offsetof(Vertex, u));
    field(2, 2, offsetof(Vertex, nx));
    field(3, 1, offsetof(Vertex, unitsPerPixel));
    field(4, 1, offsetof(Vertex, offset));
    field(5, 1, offsetof(Vertex, argb));
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return true;
}

bool NeoStrGLES3::Upload(const NeoStrHarfBuzzBatch& batch) {
    const auto& bytes = batch.outlines;
    const int limit = Integer(GL_MAX_TEXTURE_SIZE);
    if (bytes.empty() || bytes.size() % 8 || limit <= 0) return false;
    const int count = int(bytes.size() / 8);
    curveWidth = (std::min)(limit, count);
    const int rows = count / curveWidth, tail = count % curveWidth;
    const int height = rows + (tail != 0);
    if (height > limit) return false;

    // Signed int16x4 curve records, not a bitmap atlas. A partial final
    // row must not make the driver read beyond the end of the vector.
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16I, curveWidth, height, 0,
        GL_RGBA_INTEGER, GL_SHORT, nullptr);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, curveWidth, rows,
        GL_RGBA_INTEGER, GL_SHORT, bytes.data());
    if (tail) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, rows, tail, 1,
        GL_RGBA_INTEGER, GL_SHORT, bytes.data() + rows * curveWidth * 8);
    return true;
}

bool NeoStrGLES3::Submit(NeoStrHarfBuzzBatch& batch) {
    error.clear();
    if (batch.width <= 0 || batch.height <= 0 || !Integer(GL_DRAW_FRAMEBUFFER_BINDING) ||
        glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        error = "Expected a complete offscreen draw framebuffer";
        return false;
    }
    State restore;
    const bool draw = !batch.vertices.empty();
    if (draw) {
        if (!program && !Initialize()) {
            Release();
            return false;
        }
        glUseProgram(program);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glBindTexture(GL_TEXTURE_2D, texture);
        if ((batch.changed || !curveWidth) && !Upload(batch)) {
            error = "Invalid or oversized HarfBuzz curve data";
            curveWidth = 0;
            return false;
        }
        glUniform1i(widthLocation, curveWidth);
        glUniform2f(sizeLocation, float(batch.width), float(batch.height));
        glBufferData(GL_ARRAY_BUFFER, batch.vertices.size() * sizeof(Vertex),
            batch.vertices.data(), GL_STREAM_DRAW);
        if (glGetError() != GL_NO_ERROR) {
            error = "Could not upload text geometry";
            curveWidth = 0;
            return false;
        }
    }
    glViewport(0, 0, batch.width, batch.height);
    constexpr GLfloat transparent[4]{};
    glClearBufferfv(GL_COLOR, 0, transparent);
    if (draw) glDrawArrays(GL_TRIANGLES, 0, GLsizei(batch.vertices.size()));
    if (glGetError() == GL_NO_ERROR) return true;
    error = "Could not draw into the current framebuffer";
    return false;
}
