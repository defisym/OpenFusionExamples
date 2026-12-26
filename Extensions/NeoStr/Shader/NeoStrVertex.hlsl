#include "NeoStrFragment.hlsli"
#include "hb-gpu-vertex.hlsl"

cbuffer Surface : register(b0) { float2 size; };
struct Input {
    float2 position : POSITION;
    float2 uv : TEXCOORD0;
    float2 normal : NORMAL;
    float units : TEXCOORD1;
    uint offset : TEXCOORD2;
    uint tint : COLOR;
};
Fragment Main(Input v) {
    float4x4 m = float4x4(2/size.x,0,0,-1, 0,-2/size.y,0,1, 0,0,1,0, 0,0,0,1);
    hb_gpu_dilate(v.position, v.uv, v.normal, float4(v.units,0,0,-v.units), m, size);
    Fragment f;
    f.position = mul(m, float4(v.position,0,1));
    f.uv = v.uv;
    f.offset = v.offset;
    f.color = float4((v.tint >> 16) & 255, (v.tint >> 8) & 255, v.tint & 255, v.tint >> 24) / 255.0;
    return f;
}
