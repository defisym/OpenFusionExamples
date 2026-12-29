struct Fragment {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint offset : TEXCOORD1;
    nointerpolation float4 color : COLOR;
};
