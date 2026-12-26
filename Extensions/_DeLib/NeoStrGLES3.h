#pragma once

#include "NeoStrAdapter.h"
#include <string>

class NeoStrHarfBuzzBatch;

// One sink per renderer and GLES 3 context. The host binds its offscreen
// draw framebuffer for Submit, then composites icons and presents the result.
class NeoStrGLES3 final : public NeoStrFrameSink<NeoStrHarfBuzzBatch> {
    unsigned program = 0, vao = 0, buffer = 0, texture = 0;
    int sizeLocation = -1, widthLocation = -1, curveWidth = 0;
    std::string error;

    bool Initialize();
    bool Upload(const NeoStrHarfBuzzBatch& batch);
    unsigned Compile(unsigned stage);

public:
    NeoStrGLES3() = default;
    NeoStrGLES3(const NeoStrGLES3&) = delete;
    NeoStrGLES3& operator=(const NeoStrGLES3&) = delete;
    ~NeoStrGLES3() override;
    bool Submit(NeoStrHarfBuzzBatch& batch) override;
    const std::string& Error() const { return error; }

    // Release with this context current. After context loss, forget the
    // invalid names without deleting objects in a replacement context.
    void Release();
    void ContextLost();
};
