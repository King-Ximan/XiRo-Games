// XiWorld skinned vertex shader for XiRo: each vertex follows up to two bones (pelvis, torso,
// upper arms, forearms, thighs, shins, hands, three segments on every finger and thumb, feet and
// toes), blended near the joints so they bend smoothly instead of hinging like rigid parts. Shader model 4.0.
cbuffer SceneConstants : register(b0)
{
    matrix world;
    matrix viewProj;
    float4 tint;
    float4 camPosFog;
    float4 lightDir;
    float4 params;
};

cbuffer Bones : register(b1)
{
    matrix bones[46];   // model space, rest pose -> posed (RobotBoneCount in Renderer.h)
};

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
    uint4  bone   : BLENDINDICES;   // x, y: the two bones
    float  weight : BLENDWEIGHT;    // how much of bone y
};

struct VSOut
{
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
};

VSOut main(VSIn input)
{
    VSOut output;
    float4 p = float4(input.pos, 1.0f);
    float4 posed = lerp(mul(p, bones[input.bone.x]), mul(p, bones[input.bone.y]), input.weight);
    float3 n = lerp(mul(input.normal, (float3x3)bones[input.bone.x]), mul(input.normal, (float3x3)bones[input.bone.y]), input.weight);
    float4 worldPos = mul(float4(posed.xyz, 1.0f), world);
    output.pos = mul(worldPos, viewProj);
    output.worldPos = worldPos.xyz;
    output.normal = normalize(mul(n, (float3x3)world));
    output.uv = input.uv;
    return output;
}
