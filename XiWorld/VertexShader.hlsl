// XiWorld vertex shader (shader model 4.0, runs at feature level 10_0 and up)
cbuffer SceneConstants : register(b0)
{
    matrix world;
    matrix viewProj;
    float4 tint;        // rgb colour, a = emissive amount
    float4 camPosFog;   // xyz camera position, w fog density
    float4 lightDir;    // xyz direction toward the light, w: 0 solid, 1 floor, 2 hologram, 3 glow
    float4 params;      // x = time in seconds, y = glow opacity, z = rim glow
};

struct VSIn
{
    float3 pos    : POSITION;
    float3 normal : NORMAL;
    float2 uv     : TEXCOORD0;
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
    float4 worldPos = mul(float4(input.pos, 1.0f), world);
    output.pos = mul(worldPos, viewProj);
    output.worldPos = worldPos.xyz;
    output.normal = normalize(mul(input.normal, (float3x3)world));
    output.uv = input.uv;
    return output;
}
