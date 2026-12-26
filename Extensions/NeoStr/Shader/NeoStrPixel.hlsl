#include "NeoStrFragment.hlsli"

Buffer<int4> hb_gpu_atlas : register(t0);
#include "hb-gpu-fragment.hlsl"
#include "hb-gpu-draw-fragment.hlsl"

float4 Main(Fragment f) : SV_Target {
    float alpha = hb_gpu_draw(f.uv, f.offset) * f.color.a;
    return float4(f.color.rgb * alpha, alpha);
}
