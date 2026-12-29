// Scene vertex shader: one object per draw.
#include "Common.hlsli"

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
};

VSOut main(VSIn input)
{
    VSOut o;
    float4 wp = mul(float4(input.pos, 1.0f), world);
    o.pos = mul(wp, viewProj);
    o.worldPos = wp.xyz;
    o.normal = normalize(mul(input.normal, (float3x3)world));
    o.uv = input.uv;
    o.inst = float4(tint.rgb, extra.w);
    o.localPos = input.pos;
    return o;
}
