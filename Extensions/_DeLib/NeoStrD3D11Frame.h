#pragma once

#include <memory>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
class NeoStrHarfBuzzBatch;

// Borrow the actual target only for the duration of the adapter's render pass.
class NeoStrD3D11Frame {
    struct Resources;
    std::unique_ptr<Resources> gpu;
public:
    int width = 0, height = 0;
    std::unique_ptr<NeoStrHarfBuzzBatch> batch;

    NeoStrD3D11Frame();
    ~NeoStrD3D11Frame();
    bool Render(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11RenderTargetView* target);
    void ReleaseGeometry();
};
