// Instanced vertex shader for the city towers: each instance carries a 3x4 world
// matrix (as three rows) and a colour + random seed.
#include "Common.hlsli"

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
    float4 row0   : INSTROW0;
    float4 row1   : INSTROW1;
    float4 row2   : INSTROW2;
    float4 color  : INSTCOLOR;
};

VSOut main(VSIn input)
{
    VSOut o;
    float4 p = float4(input.pos, 1.0f);
    float3 wp = float3(dot(input.row0, p), dot(input.row1, p), dot(input.row2, p));
    o.pos = mul(float4(wp, 1.0f), viewProj);
    o.worldPos = wp;
    float3 n = float3(dot(input.row0.xyz, input.normal), dot(input.row1.xyz, input.normal), dot(input.row2.xyz, input.normal));
    o.normal = normalize(n);
    o.uv = input.uv;
    o.inst = input.color;
    o.localPos = input.pos;
    return o;
}
