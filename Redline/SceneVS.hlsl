// Scene vertex shader: one object per draw (also the shadow pass, with viewProj set to the light).
#include "Common.hlsli"

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
    float4 color  : COLOR0;
};

VSOut main(VSIn input)
{
    VSOut o;
    float4 wp = mul(float4(input.pos, 1.0f), world);
    o.pos = mul(wp, viewProj);
    o.worldPos = wp.xyz;
    o.normal = normalize(mul(input.normal, (float3x3)world));
    o.uv = input.uv;
    o.color = input.color;
    o.localPos = input.pos;
    return o;
}
