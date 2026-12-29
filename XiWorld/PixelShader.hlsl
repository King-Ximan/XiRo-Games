// XiWorld pixel shader (shader model 4.0). Lighting is physically based and done in linear
// colour into an HDR target: GGX specular, a low sun with soft shadows (shadow map, 3x3 PCF),
// sky light and sky reflections, height fog that picks up the sky colour. Glowing parts go
// above 1.0 so the post pass blooms them. Glow effects keep
// their look (converted to linear, not lit).
cbuffer SceneConstants : register(b0)
{
    matrix world;
    matrix viewProj;
    float4 tint;          // rgb colour (sRGB), a = emissive amount
    float4 camPosFog;     // xyz eye, w fog density
    float4 lightDir;      // xyz toward the sun, w = mode
    float4 params;        // x time, y glow opacity, z rim, w eye half
    matrix lightViewProj; // world -> shadow map
    float4 shadowInfo;    // x texel size, y shadows on, z 1 = no HDR target: write display gamma
    float4 envInfo;       // 1.43: x place (0 the landing world), y quality (0 low, 1 high), z material, w unused
};

Texture2D baseTexture : register(t0);
SamplerState baseSampler : register(s0);
Texture2D shadowMap : register(t1);
SamplerComparisonState shadowSampler : register(s1);

struct PSIn
{
    float4 pos      : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 normal   : TEXCOORD1;
    float2 uv       : TEXCOORD2;
};

static const float  PI = 3.14159265f;
// 1.43 places (envInfo.x): 0 landing world, 1 harbour at dusk, 2 lake at sunset, 3 colosseum, 4 temple ruins,
// 5 park island, 6 city streets, 7 library hall, 8 builder lab, 9 theatre hall. Indoor places light from lamps.
float Place() { return envInfo.x; }
bool Indoor() { return envInfo.x > 6.5f; }

float3 SunCol()
{
    float p = Place();
    if (p < 0.5f) return float3(1.0f, 0.78f, 0.58f) * 3.2f;      // low golden sun
    if (p < 1.5f) return float3(1.0f, 0.62f, 0.42f) * 2.6f;      // harbour dusk
    if (p < 2.5f) return float3(1.0f, 0.66f, 0.40f) * 3.0f;      // sunset over the lake
    if (p < 3.5f) return float3(1.0f, 0.93f, 0.82f) * 3.6f;      // bright afternoon in the arena
    if (p < 4.5f) return float3(1.0f, 0.80f, 0.58f) * 3.2f;      // late light in the ruins
    if (p < 5.5f) return float3(1.0f, 0.96f, 0.88f) * 3.8f;      // midday on the island
    if (p < 6.5f) return float3(1.0f, 0.90f, 0.78f) * 3.4f;      // morning streets
    if (p < 7.5f) return float3(1.0f, 0.82f, 0.60f) * 1.6f;      // warm library lamps
    if (p < 8.5f) return float3(0.70f, 0.86f, 1.0f) * 1.4f;      // cool lab light
    return float3(1.0f, 0.86f, 0.70f) * 0.5f;                    // dim theatre
}
#define SunColor SunCol()

float3 ToLinear(float3 c) { return pow(max(c, 0.0f), 2.2f); }

// Blue-hour sky: deep blue overhead, a warm glow along the horizon toward the sun.
float3 PlaceSky(float3 dir);
float3 Sky(float3 dir)
{
    [branch] if (Place() > 0.5f) return PlaceSky(dir);
    float3 L = normalize(lightDir.xyz);
    float sunSide = saturate(dot(normalize(float3(dir.x, 0.0f, dir.z) + 1e-4f), normalize(float3(L.x, 0.0f, L.z) + 1e-4f)));
    float h = saturate(dir.y);
    float3 zenith = float3(0.010f, 0.020f, 0.060f);
    float3 horizon = lerp(float3(0.070f, 0.080f, 0.150f), float3(0.42f, 0.20f, 0.12f), sunSide * sunSide);
    float3 c = lerp(horizon, zenith, pow(h, 0.5f));
    if (dir.y < 0.0f) c = lerp(horizon * 0.5f, float3(0.010f, 0.012f, 0.020f), saturate(-dir.y * 4.0f));
    float s = saturate(dot(dir, L));
    c += SunColor * (pow(s, 1500.0f) * 12.0f + pow(s, 24.0f) * 0.08f);
    return c;
}

// Skies for the 1.43 places: zenith, horizon and the glow around the sun.
static const float3 ZenTab[10] = { float3(0.010f, 0.020f, 0.060f), float3(0.03f, 0.04f, 0.12f), float3(0.08f, 0.14f, 0.32f), float3(0.10f, 0.28f, 0.62f),
    float3(0.14f, 0.22f, 0.45f), float3(0.12f, 0.32f, 0.72f), float3(0.16f, 0.30f, 0.60f), float3(0.06f, 0.04f, 0.03f), float3(0.005f, 0.012f, 0.025f), float3(0.01f, 0.005f, 0.005f) };
static const float3 HorTab[10] = { float3(0.07f, 0.08f, 0.15f), float3(0.55f, 0.28f, 0.22f), float3(0.85f, 0.48f, 0.26f), float3(0.62f, 0.72f, 0.82f),
    float3(0.80f, 0.62f, 0.42f), float3(0.62f, 0.78f, 0.92f), float3(0.78f, 0.78f, 0.80f), float3(0.16f, 0.10f, 0.06f), float3(0.02f, 0.06f, 0.10f), float3(0.04f, 0.015f, 0.015f) };
static const float3 GlowTab[10] = { float3(0, 0, 0), float3(1.0f, 0.45f, 0.25f), float3(1.0f, 0.55f, 0.25f), float3(1.0f, 0.95f, 0.85f),
    float3(1.0f, 0.75f, 0.45f), float3(1.0f, 1.0f, 0.92f), float3(1.0f, 0.92f, 0.80f), float3(0, 0, 0), float3(0, 0, 0), float3(0, 0, 0) };
int PlaceIndex() { return clamp((int)(Place() + 0.5f), 0, 9); }

float3 PlaceSky(float3 dir)
{
    int pi = PlaceIndex();
    float3 zen = ZenTab[pi], hor = HorTab[pi], glow = GlowTab[pi];
    float3 L = normalize(lightDir.xyz);
    float h = saturate(dir.y);
    float3 c = lerp(hor, zen, pow(h, 0.45f));
    if (dir.y < 0.0f) c = lerp(hor * 0.6f, hor * 0.15f, saturate(-dir.y * 3.0f));
    float s = saturate(dot(dir, L));
    [branch] if (!Indoor())
    {
        c += glow * (pow(s, 6.0f) * 0.25f) * saturate(1.0f - h * 1.5f);
        c += SunColor * (pow(s, 1500.0f) * 12.0f);
        // Soft clouds drifting across the upper sky.
        float2 cp = dir.xz / max(dir.y, 0.08f) * 0.6f + params.x * 0.004f;
        float cl = sin(cp.x * 3.1f + sin(cp.y * 2.3f)) * sin(cp.y * 2.7f + sin(cp.x * 1.7f)) * 0.5f + 0.5f;
        cl = smoothstep(0.55f, 0.9f, cl) * saturate(dir.y * 4.0f);
        c = lerp(c, hor * 1.25f + glow * 0.15f, cl * 0.45f);
    }
    return c;
}

float3 FogColor(float3 viewDir)
{
    return Sky(normalize(float3(viewDir.x, 0.03f, viewDir.z)));
}

float Fog(float3 worldPos)
{
    float dist = length(worldPos - camPosFog.xyz);
    float heightFade = exp(-max(worldPos.y, 0.0f) * 0.08f);
    float density = camPosFog.w * (Place() > 0.5f ? (Indoor() ? 0.15f : 0.35f) : 1.0f);
    return saturate(1.0f - exp(-dist * density * 0.8f * heightFade));
}

float Shadow(float3 worldPos, float3 n)
{
    if (shadowInfo.y < 0.5f) return 1.0f;
    float4 sp = mul(float4(worldPos + n * 0.05f, 1.0f), lightViewProj);
    float3 p = sp.xyz / sp.w;
    float2 uv = p.xy * float2(0.5f, -0.5f) + 0.5f;
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f || p.z > 1.0f) return 1.0f;
    float sum = 0.0f;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sum += shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(x, y) * shadowInfo.x, p.z - 0.0012f);
    return sum / 9.0f;
}

float3 Shade(float3 albedo, float3 n, float3 worldPos, float rough, float metal, float ao)
{
    float3 V = normalize(camPosFog.xyz - worldPos);
    float3 L = normalize(lightDir.xyz);
    float3 H = normalize(L + V);
    float NdotL = saturate(dot(n, L));
    float NdotV = max(dot(n, V), 1e-3f);
    float NdotH = saturate(dot(n, H));
    float VdotH = saturate(dot(V, H));

    float a = rough * rough, a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0f) + 1.0f;
    float D = a2 / (PI * d * d);
    float k = (rough + 1.0f) * (rough + 1.0f) / 8.0f;
    float G = (NdotL / (NdotL * (1.0f - k) + k)) * (NdotV / (NdotV * (1.0f - k) + k));
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metal);
    float3 F = F0 + (1.0f - F0) * pow(1.0f - VdotH, 5.0f);
    float3 spec = D * G * F / max(4.0f * NdotV * NdotL, 1e-3f);
    float3 kd = (1.0f - F) * (1.0f - metal);

    float shadow = Shadow(worldPos, n);
    float3 direct = (kd * albedo / PI + spec) * SunColor * NdotL * shadow;

    // Sky light from above, bounce from below, and the sky reflected in glossy surfaces.
    float3 skyAmb = lerp(float3(0.020f, 0.018f, 0.020f), float3(0.10f, 0.12f, 0.20f), n.y * 0.5f + 0.5f);
    if (Place() > 0.5f)
    {
        int pi = PlaceIndex();
        float3 zen = ZenTab[pi], hor = HorTab[pi];
        skyAmb = Indoor() ? lerp(float3(0.03f, 0.025f, 0.02f), hor * 0.6f + SunColor * 0.06f, n.y * 0.5f + 0.5f)
                          : lerp(hor * 0.25f, zen * 0.9f + hor * 0.2f, n.y * 0.5f + 0.5f);
    }
    float3 R = reflect(-V, n);
    float3 Fr = F0 + (max(1.0f - rough, F0) - F0) * pow(1.0f - NdotV, 5.0f);
    float3 env = Sky(R) * Fr * (1.0f - rough * 0.8f);
    return (kd * albedo * skyAmb + env) * ao + direct;
}

// ------------------------------------------------------------------ 1.43 materials
float Hash3(float3 p)
{
    p = frac(p * 0.3183099f + 0.1f);
    p *= 17.0f;
    return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
}
float Noise3(float3 x)
{
    float3 i = floor(x);
    float3 f = frac(x);
    f = f * f * (3.0f - 2.0f * f);
    return lerp(lerp(lerp(Hash3(i + float3(0, 0, 0)), Hash3(i + float3(1, 0, 0)), f.x),
                     lerp(Hash3(i + float3(0, 1, 0)), Hash3(i + float3(1, 1, 0)), f.x), f.y),
                lerp(lerp(Hash3(i + float3(0, 0, 1)), Hash3(i + float3(1, 0, 1)), f.x),
                     lerp(Hash3(i + float3(0, 1, 1)), Hash3(i + float3(1, 1, 1)), f.x), f.y), f.z);
}
float Fbm(float3 p)
{
    // Two octaves on Low (the Celeron laptop), four on High.
    float v = Noise3(p) * 0.5f + Noise3(p * 2.03f) * 0.25f;
    if (envInfo.y > 0.5f) v += Noise3(p * 4.01f) * 0.125f + Noise3(p * 8.05f) * 0.0625f;
    else v *= 1.33f;
    return v;
}
// Height fields for bumpy surfaces (metres). The normal is tilted by their slope, found by small steps,
// so there are no textures and no screen-space slopes inside branches.
float HeightOf(float kind, float3 p)
{
    [branch] if (kind < 1.5f) return (Noise3(p * float3(1.5f, 14.0f, 1.5f)) * 0.6f + Noise3(p * 40.0f) * 0.15f) * 0.004f;   // wood
    if (kind < 2.5f) return (Noise3(p * 1.6f) * 0.7f + Noise3(p * 6.4f) * 0.3f) * 0.03f;                         // stone
    if (kind < 3.5f) return Noise3(p * 35.0f) * 0.006f + sin(p.x * 0.8f) * sin(p.z * 0.9f) * 0.03f;             // grass
    if (kind < 4.5f) return (sin(p.x * 2.0f + sin(p.z * 0.7f) * 2.0f) * 0.5f + 0.5f) * 0.02f;                    // sand ripples
    float t = params.x;                                                                                            // water
    return (sin(p.x * 1.7f + t * 1.3f) * 0.5f + sin(p.z * 2.3f - t * 1.1f) * 0.35f + sin((p.x + p.z) * 4.1f + t * 2.2f) * 0.15f) * 0.05f;
}
float3 Bump(float3 n, float3 p, float kind, float strength)
{
    const float e = 0.02f;
    float h0 = HeightOf(kind, p);
    float3 g = float3(HeightOf(kind, p + float3(e, 0, 0)) - h0, HeightOf(kind, p + float3(0, e, 0)) - h0, HeightOf(kind, p + float3(0, 0, e)) - h0) / e;
    g -= n * dot(g, n);
    return normalize(n - g * strength);
}

// Materials: 1 wood, 2 gold, 3 steel, 4 stone, 5 water, 6 paper lantern, 7 paint, 8 grass and earth, 9 cloth,
// 10 glowing glass, 11 armour, 12 parchment, 13 sand, 14 dark lab floor, 15 carpet, 16 brass.
void MaterialSurface(float m, float3 p, inout float3 n, inout float3 albedo, out float rough, out float metal, out float ao, out float glowScale)
{
    rough = 0.5f; metal = 0.0f; glowScale = 0.15f;
    // Contact shadow near the ground, so things sit on it.
    ao = Indoor() ? 1.0f : lerp(0.55f, 1.0f, saturate(p.y * 2.0f + 0.25f));
    [branch] if (m < 1.5f)        // wood: grain along the length, darker rings
    {
        float g = Noise3(p * float3(1.5f, 14.0f, 1.5f)) * 0.6f + Noise3(p * 40.0f) * 0.15f;
        float rings = frac((p.x + p.z) * 3.0f + g * 3.0f);
        albedo *= lerp(0.62f, 1.12f, smoothstep(0.0f, 0.6f, rings)) * (0.85f + 0.3f * g);
        rough = 0.62f;
        n = Bump(n, p, 1.0f, 1.0f);
    }
    else if (m < 2.5f)   // polished gold
    {
        float w = Noise3(p * 18.0f);
        metal = 1.0f; rough = 0.16f + 0.08f * w;
        albedo = max(albedo, float3(0.05f, 0.04f, 0.0f)) * 1.1f;
        glowScale = 0.1f;
    }
    else if (m < 3.5f)   // brushed steel
    {
        float streak = Noise3(p * float3(2.0f, 60.0f, 2.0f));
        metal = 0.9f; rough = 0.28f + 0.12f * streak;
        albedo *= 0.85f + 0.2f * streak;
    }
    else if (m < 4.5f)   // carved stone: blotches, cracks and a rough bumpy face
    {
        float h = Fbm(p * 1.6f);
        float crack = smoothstep(0.02f, 0.0f, abs(Noise3(p * 3.0f) - 0.5f) - 0.01f);
        albedo *= lerp(0.55f, 1.05f, h) * (1.0f - 0.45f * crack);
        rough = 0.86f;
        n = Bump(n, p, 2.0f, 1.0f);
        ao *= 1.0f - 0.25f * crack;
    }
    else if (m < 5.5f)   // water: deep colour, moving ripples, sharp sky reflections
    {
        float t = params.x;
        float h = sin(p.x * 1.7f + t * 1.3f) * 0.5f + sin(p.z * 2.3f - t * 1.1f) * 0.35f + sin((p.x + p.z) * 4.1f + t * 2.2f) * 0.15f;
        if (envInfo.y > 0.5f) h += Noise3(float3(p.x * 3.0f, t * 0.6f, p.z * 3.0f)) * 0.3f;
        n = normalize(Bump(n, p, 5.0f, 1.0f) + float3(0, 0.4f, 0));
        albedo = float3(0.004f, 0.022f, 0.032f) + albedo * 0.02f;
        rough = 0.04f; metal = 0.0f; ao = 1.0f; glowScale = 0.0f;
    }
    else if (m < 6.5f)   // paper lantern: ribbed, glowing from inside
    {
        float rib = 0.75f + 0.25f * abs(sin(p.y * 40.0f));
        albedo *= rib;
        rough = 0.7f; glowScale = 1.0f;
    }
    else if (m < 7.5f)   // glossy paint
    {
        rough = 0.24f; albedo *= 0.92f + 0.12f * Noise3(p * 6.0f);
    }
    else if (m < 8.5f)   // grass and earth
    {
        float h = Fbm(p * 0.8f);
        float blades = Noise3(p * 35.0f);
        float3 grass = lerp(float3(0.05f, 0.12f, 0.025f), float3(0.16f, 0.26f, 0.06f), blades);
        float3 earth = float3(0.16f, 0.11f, 0.06f);
        albedo = lerp(earth, grass, smoothstep(0.35f, 0.6f, h)) * (0.8f + 0.4f * h);
        rough = 0.95f;
        n = Bump(n, p, 3.0f, 1.0f);
    }
    else if (m < 9.5f)   // cloth: woven, soft
    {
        float weave = 0.85f + 0.15f * sin(p.x * 120.0f) * sin(p.y * 120.0f + p.z * 120.0f);
        albedo *= weave * (0.9f + 0.2f * Noise3(p * 5.0f));
        rough = 0.9f;
    }
    else if (m < 10.5f)  // glowing glass and energy: clear, glossy, the glow stays
    {
        rough = 0.06f; metal = 0.0f; glowScale = 1.0f;
    }
    else if (m < 11.5f)  // armour: dark metal plates with seams
    {
        float2 q = frac(float2(p.y * 3.0f, (p.x + p.z) * 2.0f));
        float seam = 1.0f - smoothstep(0.0f, 0.04f, min(min(q.x, 1.0f - q.x), min(q.y, 1.0f - q.y)));
        metal = 0.85f; rough = 0.38f + 0.1f * Noise3(p * 10.0f);
        albedo *= 1.0f - 0.55f * seam;
    }
    else if (m < 12.5f)  // parchment
    {
        float b = Fbm(p * 3.0f);
        albedo = lerp(float3(0.55f, 0.43f, 0.26f), float3(0.85f, 0.76f, 0.56f), b);
        rough = 0.8f;
    }
    else if (m < 13.5f)  // sand
    {
        float d = Noise3(p * 50.0f);
        float r = sin(p.x * 2.0f + Noise3(p * 0.7f) * 4.0f) * 0.5f + 0.5f;
        albedo = float3(0.62f, 0.50f, 0.32f) * (0.85f + 0.2f * d);
        rough = 0.92f;
        n = Bump(n, p, 4.0f, 1.0f);
    }
    else if (m < 14.5f)  // lab floor: dark glossy tiles with fine seams
    {
        float2 q = frac(p.xz * 0.5f);
        float seam = 1.0f - smoothstep(0.0f, 0.01f, min(min(q.x, 1.0f - q.x), min(q.y, 1.0f - q.y)));
        albedo = float3(0.012f, 0.016f, 0.022f) * (1.0f - 0.5f * seam);
        rough = 0.12f; metal = 0.2f; ao = 1.0f;
    }
    else if (m < 15.5f)  // carpet
    {
        albedo *= 0.8f + 0.3f * Noise3(p * 30.0f);
        rough = 1.0f;
    }
    else                 // brass
    {
        metal = 1.0f; rough = 0.3f + 0.15f * Noise3(p * 12.0f);
        albedo = albedo * float3(0.95f, 0.8f, 0.55f);
    }
}

float4 Colour(PSIn input)
{
    float mode = lightDir.w;
    float3 n = normalize(input.normal);
    float4 result = float4(0.0f, 0.0f, 0.0f, 1.0f);

    [branch] if (mode > 5.5f)
    {
        // Sky dome.
        result = float4(Sky(normalize(input.worldPos - camPosFog.xyz)), 1.0f);
    }
    else if (mode > 4.5f)
    {
        // Video. params.w picks the part of the frame this eye sees:
        // 0 all, 1 left half, 2 right half, 3 top half, 4 bottom half (3D videos).
        float2 uv = input.uv;
        if (params.w > 3.5f)      uv.y = 0.5f + uv.y * 0.5f;
        else if (params.w > 2.5f) uv.y = uv.y * 0.5f;
        else if (params.w > 1.5f) uv.x = 0.5f + uv.x * 0.5f;
        else if (params.w > 0.5f) uv.x = uv.x * 0.5f;
        result = float4(ToLinear(baseTexture.Sample(baseSampler, uv).rgb * tint.rgb), 1.0f);
    }
    else if (mode > 3.5f)
    {
        // Glass panel: a premultiplied texture added as light, params.y = opacity.
        float4 t = baseTexture.Sample(baseSampler, input.uv);
        result = float4(ToLinear(t.rgb * tint.rgb) * 1.15f, params.y);
    }
    else if (mode > 2.5f)
    {
        // Glow: flat colour for additive blending, params.y = opacity,
        // params.z = how much the edges facing away glow brighter.
        float3 toEye = normalize(camPosFog.xyz - input.worldPos);
        float rim = pow(1.0f - abs(dot(n, toEye)), 2.0f);
        result = float4(ToLinear(tint.rgb * (1.0f + params.z * (2.0f * rim - 0.4f))) * 1.3f, params.y);
    }
    else
    {
    float3 viewDir = normalize(input.worldPos - camPosFog.xyz);
    float fog = Fog(input.worldPos);

    if (mode > 1.5f)
    {
        // Hologram: see-through, bright at the edges, with moving scan lines. Glows past 1.0 for bloom.
        float3 toEye = -viewDir;
        float rim = pow(1.0f - abs(dot(n, toEye)), 2.0f);
        float scan = 0.65f + 0.35f * sin(input.worldPos.y * 38.0f - params.x * 5.0f);
        float flicker = 0.92f + 0.08f * sin(params.x * 23.0f + input.worldPos.x * 3.0f);
        float3 c = ToLinear(tint.rgb);
        float3 holo = c * (0.35f + 2.2f * rim) * scan * flicker + c * tint.a * 1.5f;
        float alpha = saturate(0.25f + 0.65f * rim + 0.1f * scan);
        result = float4(lerp(holo, FogColor(viewDir), fog * 0.7f), alpha * (1.0f - fog * 0.7f));
    }
    else
    {
    float3 lit;
    if (mode > 0.5f)
    {
        // Floor: dark polished tiles that reflect the sky, with glowing cyan grid lines every metre.
        float2 cell = floor(input.worldPos.xz);
        float checker = fmod(abs(cell.x + cell.y), 2.0f);
        float3 albedo = lerp(float3(0.010f, 0.014f, 0.020f), float3(0.016f, 0.030f, 0.042f), checker);
        float2 f = abs(frac(input.worldPos.xz) - 0.5f);
        float gridLine = smoothstep(0.465f, 0.49f, max(f.x, f.y));
        lit = Shade(albedo, float3(0.0f, 1.0f, 0.0f), input.worldPos, 0.22f, 0.0f, 1.0f);
        lit += float3(0.0f, 0.70f, 1.0f) * gridLine * 1.6f;
    }
    else
    {
        // Solid: texture times tint, satin finish; emissive parts glow.
        float3 albedo = ToLinear(tint.rgb * baseTexture.Sample(baseSampler, input.uv).rgb);
        [branch] if (envInfo.z > 0.5f)
        {
            // 1.43: a real material (wood, gold, stone, water...) for the quest, lab and theatre places.
            float rough, metal, ao;
            float3 mn = n;
            float glowScale = 1.0f;
            MaterialSurface(envInfo.z, input.worldPos, mn, albedo, rough, metal, ao, glowScale);
            lit = Shade(albedo, mn, input.worldPos, rough, metal, ao);
            lit += albedo * tint.a * 2.5f * glowScale;
        }
        else
        {
        lit = Shade(albedo, n, input.worldPos, 0.42f, 0.05f, 1.0f);
        lit += albedo * tint.a * 2.5f;
        }
    }
    result = float4(lerp(lit, FogColor(viewDir), fog), 1.0f);
    }
    }
    return result;
}

float4 main(PSIn input) : SV_TARGET
{
    float4 c = Colour(input);
    if (shadowInfo.z > 0.5f) c.rgb = pow(saturate(c.rgb), 1.0f / 2.2f);   // drawing straight to the screen
    return c;
}
