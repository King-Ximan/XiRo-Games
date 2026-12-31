// Scene vertex shader for XiRo's skin (Lantern 1.9): each vertex follows up to two of 46 bones (hips,
// chest, arms, legs and, from 1.9, wrists, every finger and thumb joint, ankles and toes), blended near
// the joints. The bones are full world matrices, so 'world' is not used. Same outputs as SceneBendVS.
#include "Common.hlsli"

cbuffer SkinBones : register(b4)
{
    matrix bones[46];
};

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
    uint4  bone   : BLENDINDICES;   // x, y: the two bones
    float  weight : BLENDWEIGHT;    // how much of bone y
};

VSOut main(VSIn input)
{
    VSOut o;
    float4 p = float4(input.pos, 1.0f);
    float4 wp = lerp(mul(p, bones[input.bone.x]), mul(p, bones[input.bone.y]), input.weight);
    float3 n = lerp(mul(input.normal, (float3x3)bones[input.bone.x]), mul(input.normal, (float3x3)bones[input.bone.y]), input.weight);
    o.pos = mul(wp, viewProj);
    o.worldPos = wp.xyz;
    o.normal = normalize(n);
    o.uv = input.uv;
    o.inst = float4(tint.rgb, extra.w);
    o.localPos = input.pos;
    return o;
}
