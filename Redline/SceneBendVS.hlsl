// XiRo's jointed parts (from Lantern): one mesh part bends at a joint (knee, elbow, waist).
// Vertices on one side of the joint follow world, on the other follow bendWorld, with a short
// blend band across the joint so the shell stays in one piece.
#include "Common.hlsli"

cbuffer BendConstants : register(b3)
{
    matrix bendWorld;
    float4 bend;           // x = joint height (model space), y = half width of the blend band,
                           // z = 1: below the joint bends (limbs), -1: above the joint bends (waist)
};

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
    float t = saturate((bend.x - input.pos.y) / max(2.0f * bend.y, 1e-4f) + 0.5f);   // 1 below the joint
    float w = bend.z > 0.0f ? t : 1.0f - t;
    w = w * w * (3.0f - 2.0f * w);
    float4 a = mul(float4(input.pos, 1.0f), world);
    float4 b = mul(float4(input.pos, 1.0f), bendWorld);
    float4 wp = lerp(a, b, w);
    float3 na = mul(input.normal, (float3x3)world);
    float3 nb = mul(input.normal, (float3x3)bendWorld);
    o.pos = mul(wp, viewProj);
    o.worldPos = wp.xyz;
    o.normal = normalize(lerp(na, nb, w));
    o.uv = input.uv;
    o.color = input.color;
    o.localPos = input.pos;
    return o;
}
