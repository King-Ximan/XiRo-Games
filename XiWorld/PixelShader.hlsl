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
static const float3 SunColor = float3(1.0f, 0.78f, 0.58f) * 3.2f;   // low golden sun

float3 ToLinear(float3 c) { return pow(max(c, 0.0f), 2.2f); }

// Blue-hour sky: deep blue overhead, a warm glow along the horizon toward the sun.
float3 Sky(float3 dir)
{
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

float3 FogColor(float3 viewDir)
{
    return Sky(normalize(float3(viewDir.x, 0.03f, viewDir.z)));
}

float Fog(float3 worldPos)
{
    float dist = length(worldPos - camPosFog.xyz);
    float heightFade = exp(-max(worldPos.y, 0.0f) * 0.08f);
    return saturate(1.0f - exp(-dist * camPosFog.w * 0.8f * heightFade));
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
    float3 R = reflect(-V, n);
    float3 Fr = F0 + (max(1.0f - rough, F0) - F0) * pow(1.0f - NdotV, 5.0f);
    float3 env = Sky(R) * Fr * (1.0f - rough * 0.8f);
    return (kd * albedo * skyAmb + env) * ao + direct;
}

float4 Colour(PSIn input)
{
    float mode = lightDir.w;
    float3 n = normalize(input.normal);
    float4 result = float4(0.0f, 0.0f, 0.0f, 1.0f);

    if (mode > 5.5f)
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
        lit = Shade(albedo, n, input.worldPos, 0.42f, 0.05f, 1.0f);
        lit += albedo * tint.a * 2.5f;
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
