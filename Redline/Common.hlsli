// XiRo: Redline - constants shared by the scene shaders (shader model 4.0).
// The C++ mirrors are in GpuTypes.h.

cbuffer FrameConstants : register(b0)
{
    matrix viewProj;
    matrix shadowViewProj;
    float4 camPos;         // xyz camera position, w = time in seconds
    float4 sunDir;         // xyz toward the sun (or moon), w = shadow map texel size
    float4 sunColor;       // rgb, w = ambient strength
    float4 skyTop;         // rgb, w = night (0 day .. 1 night)
    float4 skyHorizon;     // rgb, w = fog density
    float4 fogColor;       // rgb, w = wetness (shiny roads)
    float4 groundColor;    // rgb, w = water level
    float4 headlight;      // xyz the player's headlights, w = strength
    float4 headDir;        // xyz where they point, w = cosine of the beam edge
    float4 lightPos[16];   // xyz, w = radius
    float4 lightColor[16]; // rgb
    float4 params;         // x = point lights in use, y = 1 with shadows, z = 1 in the shadow pass, w = unused
};

cbuffer ObjectConstants : register(b1)
{
    matrix world;
    float4 tint;           // rgb colour, a = alpha
    float4 material;       // x = material, y = roughness, z = metalness, w = emissive strength
    float4 extra;          // per material (paint: flake; ghost: pulse)
};

struct VSOut
{
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
    float4 color    : TEXCOORD3;
    float3 localPos : TEXCOORD4;
};

// Materials (Track.h).
#define MAT_LIT       0
#define MAT_ASPHALT   1
#define MAT_TERRAIN   2
#define MAT_WATER     3
#define MAT_SKY       4
#define MAT_EMISSIVE  5
#define MAT_PAINT     6
#define MAT_DIRT      7
#define MAT_FACADE    8
#define MAT_GLASS     9
#define MAT_GHOST     10
#define MAT_TEXTURED  11
#define MAT_CURB      12
#define MAT_FOLIAGE   13
#define MAT_PARTICLE  14
#define MAT_CONCRETE  15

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

float Fbm2(float2 p)
{
    float v = 0.0f, a = 0.5f;
    [unroll] for (int i = 0; i < 4; ++i) { v += a * Noise2(p); p = p * 2.03f + 17.1f; a *= 0.5f; }
    return v;
}
