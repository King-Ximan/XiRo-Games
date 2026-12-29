// XiRo: Lantern Over Victoria - constants shared by the scene shaders (shader model 4.0).

cbuffer FrameConstants : register(b0)
{
    matrix viewProj;
    matrix shadowViewProj;
    matrix reflViewProj;   // centre camera, used to look up the planar reflection
    float4 camPos;         // xyz camera position, w = time in seconds (slowed by Foresight)
    float4 sunDir;         // xyz direction toward the key light, w = shadow map texel size
    float4 sunColor;       // rgb key light, w = ambient strength
    float4 fogColor;       // rgb, w = density
    float4 frameParams;    // x = 1 in the reflection pass, y = mirror height, z = lightning flash, w = wetness
    float4 effects;        // x = Foresight, y = Mirror Veil, z = Overclock, w = Resonance Scan
    float4 lightPos[8];    // xyz position, w = radius
    float4 lightColor[8];  // rgb colour
    float4 camRight;       // xyz camera right, w = number of point lights
    float4 camUp;          // xyz camera up, w = how far the sky lattice has opened (0..1)
    float4 rainParams;     // x = box size, y = box height, z = fall speed, w = streak length scale
};

cbuffer ObjectConstants : register(b1)
{
    matrix world;
    float4 tint;           // rgb colour, a = emissive
    float4 material;       // x = mode, y = specular, z = shininess, w = alpha
    float4 extra;          // per-mode values
};

struct VSOut
{
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
    float4 inst     : TEXCOORD3;   // instance colour + seed (buildings) or tint
    float3 localPos : TEXCOORD4;
};

float Hash11(float n) { return frac(sin(n) * 43758.5453123f); }
float Hash21(float2 p) { return frac(sin(dot(p, float2(127.1f, 311.7f))) * 43758.5453123f); }
float Hash31(float3 p) { return frac(sin(dot(p, float3(127.1f, 311.7f, 74.7f))) * 43758.5453123f); }

float Noise2(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = Hash21(i);
    float b = Hash21(i + float2(1, 0));
    float c = Hash21(i + float2(0, 1));
    float d = Hash21(i + float2(1, 1));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float Noise3(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    float3 u = f * f * (3.0f - 2.0f * f);
    float n000 = Hash31(i), n100 = Hash31(i + float3(1, 0, 0));
    float n010 = Hash31(i + float3(0, 1, 0)), n110 = Hash31(i + float3(1, 1, 0));
    float n001 = Hash31(i + float3(0, 0, 1)), n101 = Hash31(i + float3(1, 0, 1));
    float n011 = Hash31(i + float3(0, 1, 1)), n111 = Hash31(i + float3(1, 1, 1));
    return lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
                lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
}

float Fbm2(float2 p)
{
    float v = 0.0f, a = 0.5f;
    [unroll] for (int i = 0; i < 5; ++i) { v += a * Noise2(p); p = p * 2.03f + 17.1f; a *= 0.5f; }
    return v;
}
