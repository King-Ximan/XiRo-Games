// XiRo: Redline - scene pixel shader. Physically based light (GGX specular, Lambert diffuse) from
// the sun or moon with soft shadows, a sky that also lights the scene and shows in reflections,
// street lamps, the player's headlights, and fog. Most surfaces are drawn in code here: wet
// asphalt with its lines, dirt with ruts, kerbs, grass and rock, building windows that light up
// at night, car paint with a clear coat, glass, water, and Tripo-textured models.
#include "Common.hlsli"

Texture2D albedoTex : register(t0);
Texture2D shadowMap : register(t1);
SamplerState linearWrap : register(s0);
SamplerComparisonState shadowCmp : register(s1);

static const float PI = 3.14159265f;

float3 SkyColor(float3 d, bool withSun)
{
    float night = skyTop.w;
    float up = saturate(d.y);
    float3 col = lerp(skyHorizon.rgb, skyTop.rgb, pow(up, 0.45f));
    if (d.y < 0.0f) col = lerp(skyHorizon.rgb, groundColor.rgb * 0.5f + skyHorizon.rgb * 0.25f, saturate(-d.y * 5.0f));
    float sd = dot(d, sunDir.xyz);
    float glow = pow(saturate(sd), 6.0f) * 0.10f + pow(saturate(sd), 48.0f) * 0.25f;
    col += sunColor.rgb * glow * (1.0f - 0.6f * night);
    if (withSun)
    {
        float disc = smoothstep(0.99955f, 0.9998f, sd);
        col += sunColor.rgb * disc * lerp(60.0f, 9.0f, night);
        // Stars at night.
        if (night > 0.3f && d.y > 0.02f)
        {
            float3 cell = floor(d * 260.0f);
            float h = Hash31(cell);
            float star = step(0.9965f, h) * smoothstep(0.02f, 0.25f, d.y);
            col += star * night * (0.6f + 2.0f * frac(h * 91.7f));
        }
        // Clouds by day: a thin layer above.
        if (night < 0.6f && d.y > 0.01f)
        {
            float2 p = d.xz / max(d.y, 0.05f) * 1.6f + camPos.w * 0.004f;
            float c = smoothstep(0.48f, 0.78f, Fbm2(p));
            float3 cloudCol = lerp(float3(1.0f, 1.0f, 1.0f) * (0.75f + 0.6f * sunColor.rgb * 0.3f), skyHorizon.rgb, 0.2f);
            col = lerp(col, cloudCol, c * smoothstep(0.01f, 0.2f, d.y) * (1.0f - night));
        }
        // City glow on the horizon at night.
        col += float3(0.20f, 0.09f, 0.05f) * night * pow(1.0f - abs(d.y), 14.0f) * 0.6f;
    }
    return col;
}

float Shadow(float3 worldPos, float3 n)
{
    if (params.y < 0.5f) return 1.0f;
    float4 sp = mul(float4(worldPos + n * 0.06f, 1.0f), shadowViewProj);
    float3 p = sp.xyz / sp.w;
    float2 uv = float2(p.x * 0.5f + 0.5f, -p.y * 0.5f + 0.5f);
    if (any(uv < 0.0f) || any(uv > 1.0f) || p.z > 1.0f) return 1.0f;
    float texel = sunDir.w;
    float s = 0.0f;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            s += shadowMap.SampleCmpLevelZero(shadowCmp, uv + float2(x, y) * texel * 1.2f, p.z - 0.0008f);
    return s / 9.0f;
}

float D_GGX(float nh, float a)
{
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0f) + 1.0f;
    return a2 / (PI * d * d + 1e-6f);
}

float V_Smith(float nv, float nl, float a)
{
    float k = a * 0.5f;
    return 0.25f / ((nv * (1.0f - k) + k) * (nl * (1.0f - k) + k) + 1e-5f);
}

float3 Fresnel(float3 f0, float vh)
{
    return f0 + (1.0f - f0) * pow(1.0f - vh, 5.0f);
}

// Light from one direction: diffuse plus specular.
float3 Light(float3 N, float3 V, float3 L, float3 radiance, float3 albedo, float rough, float metal)
{
    float nl = saturate(dot(N, L));
    if (nl <= 0.0f) return 0.0f;
    float3 H = normalize(L + V);
    float nv = saturate(dot(N, V)) + 1e-3f;
    float nh = saturate(dot(N, H));
    float vh = saturate(dot(V, H));
    float a = max(rough * rough, 0.002f);
    float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metal);
    float3 F = Fresnel(f0, vh);
    float3 spec = D_GGX(nh, a) * V_Smith(nv, nl, a) * F;
    float3 diff = (1.0f - F) * (1.0f - metal) * albedo / PI;
    return (diff + spec) * radiance * nl;
}

float4 main(VSOut input) : SV_TARGET
{
    int mode = (int)(material.x + 0.5f);
    float3 toCam = camPos.xyz - input.worldPos;
    float dist = length(toCam);
    float3 V = toCam / max(dist, 1e-4f);
    float night = skyTop.w;
    float time = camPos.w;

    if (mode == MAT_SKY) return float4(SkyColor(-V, true), 1.0f);

    float3 N = normalize(input.normal);
    if (dot(N, V) < 0.0f && mode != MAT_FOLIAGE) N = -N;   // drawn without culling: light the side we see
    float3 albedo = input.color.rgb * tint.rgb;
    float rough = material.y;
    float metal = material.z;
    float3 emissive = 0.0f;
    float alpha = tint.a;
    float wet = 0.0f;
    float clearcoat = 0.0f;
    float sss = 0.0f;
    float specScale = 1.0f;

    if (mode == MAT_EMISSIVE)
    {
        float3 e = input.color.rgb * tint.rgb * max(material.w, 1.0f);
        float fogE = 1.0f - exp(-dist * skyHorizon.w * 0.6f);
        return float4(lerp(e, fogColor.rgb, fogE), alpha);
    }
    if (mode == MAT_PARTICLE)
    {
        float r = length(input.uv - 0.5f) * 2.0f;
        float a = input.color.a * tint.a * saturate(1.0f - r * r);
        float3 lit = input.color.rgb * tint.rgb * (sunColor.w * lerp(skyHorizon.rgb, skyTop.rgb, 0.5f) * 1.5f + sunColor.rgb * 0.25f);
        lit += input.color.rgb * material.w;   // sparks glow
        return float4(lit, a);
    }

    if (mode == MAT_TEXTURED)
    {
        float4 t = albedoTex.Sample(linearWrap, input.uv);
        albedo *= pow(abs(t.rgb), 2.2f);
        alpha *= t.a;
        emissive = albedo * material.w;
    }
    else if (mode == MAT_ASPHALT)
    {
        float lat = input.uv.x, s = input.uv.y, hw = input.color.a;
        float grain = Noise2(input.worldPos.xz * 4.0f) * 0.5f + Noise2(input.worldPos.xz * 0.35f) * 0.5f;
        albedo = input.color.rgb * tint.rgb * (0.7f + 0.6f * grain);
        // Tyre-polished racing line, darker and smoother.
        float worn = smoothstep(2.5f, 0.0f, abs(abs(lat) - 1.6f)) * 0.25f;
        albedo *= 1.0f - worn * 0.3f;
        float paint = 0.0f;
        float edge = abs(lat);
        paint = max(paint, step(hw - 0.42f, edge) * step(edge, hw - 0.25f));
        paint = max(paint, step(edge, 0.09f) * step(frac(s / 10.0f), 0.45f));
        albedo = lerp(albedo, float3(0.82f, 0.82f, 0.78f), paint * 0.9f);
        // Wet patches where the road is low and worn.
        float puddle = smoothstep(0.45f, 0.7f, Fbm2(input.worldPos.xz * 0.08f));
        wet = fogColor.w * saturate(0.35f + 0.65f * puddle);
        rough = lerp(rough, 0.18f, wet) - worn * 0.15f;
        albedo *= 1.0f - wet * 0.45f;
    }
    else if (mode == MAT_DIRT)
    {
        float lat = input.uv.x;
        float n = Fbm2(input.worldPos.xz * 0.9f);
        float pebbles = step(0.82f, Noise2(input.worldPos.xz * 9.0f));
        albedo = input.color.rgb * tint.rgb * (0.65f + 0.7f * n);
        albedo = lerp(albedo, float3(0.30f, 0.28f, 0.25f), pebbles * 0.5f);
        // Two ruts worn in by the racing.
        float rut = smoothstep(0.9f, 0.0f, abs(abs(lat) - 1.7f));
        albedo *= 1.0f - 0.25f * rut;
        rough = 0.95f;
    }
    else if (mode == MAT_CURB)
    {
        float stripe = step(0.5f, frac(input.uv.y / 3.0f));
        albedo = lerp(float3(0.75f, 0.05f, 0.04f), float3(0.85f, 0.85f, 0.85f), stripe);
        rough = 0.5f;
    }
    else if (mode == MAT_TERRAIN)
    {
        float n = Fbm2(input.worldPos.xz * 0.05f);
        float fine = Noise2(input.worldPos.xz * 1.3f);
        float slope = 1.0f - N.y;
        float3 grass = input.color.rgb * (0.7f + 0.6f * n) * (0.85f + 0.3f * fine);
        float3 dry = float3(0.42f, 0.36f, 0.20f) * (0.8f + 0.4f * fine);
        float3 rock = float3(0.36f, 0.35f, 0.33f) * (0.75f + 0.5f * fine);
        albedo = lerp(grass, dry, smoothstep(0.55f, 0.75f, n));
        albedo = lerp(albedo, rock, smoothstep(0.28f, 0.45f, slope + (fine - 0.5f) * 0.1f));
        rough = 0.95f;
    }
    else if (mode == MAT_CONCRETE)
    {
        float n = Noise2(input.worldPos.xz * 0.7f) * 0.6f + Noise2(input.worldPos.xz * 5.0f) * 0.4f;
        albedo = input.color.rgb * tint.rgb * (0.8f + 0.4f * n);
        // Paving joints on flat ground.
        float2 g = frac(input.worldPos.xz / 3.0f);
        float joint = (1.0f - step(0.03f, g.x) * step(0.03f, g.y)) * step(0.7f, N.y);
        albedo *= 1.0f - joint * 0.35f;
        wet = fogColor.w * 0.5f * step(0.7f, N.y);
        rough = lerp(rough, 0.3f, wet);
    }
    else if (mode == MAT_FOLIAGE)
    {
        float n = Noise2(input.worldPos.xz * 2.0f + input.worldPos.y * 1.7f);
        albedo *= 0.7f + 0.6f * n;
        sss = 0.35f;
        rough = 0.85f;
    }
    else if (mode == MAT_FACADE)
    {
        float seed = input.color.a;
        bool roof = abs(N.y) > 0.5f;
        if (!roof)
        {
            float h = abs(N.x) > abs(N.z) ? input.worldPos.z : input.worldPos.x;
            float y = input.worldPos.y;
            float2 cell = float2(floor(h / 2.6f), floor(y / 3.6f));
            float2 f = float2(frac(h / 2.6f), frac(y / 3.6f));
            float win = step(0.14f, f.x) * step(f.x, 0.86f) * step(0.22f, f.y) * step(f.y, 0.86f);
            float rnd = Hash21(cell + seed * 97.0f);
            // Window glass reflects; at night many rooms are lit.
            float3 frame = albedo;
            float3 glass = float3(0.03f, 0.04f, 0.05f) + 0.04f * Hash21(cell * 1.7f + seed);
            albedo = lerp(frame, glass, win);
            rough = lerp(0.8f, 0.08f, win);
            metal = lerp(0.0f, 0.6f, win);
            float lit = step(rnd, 0.12f + 0.5f * night) * win;
            float3 warm = lerp(float3(1.0f, 0.72f, 0.42f), float3(0.65f, 0.85f, 1.0f), step(0.7f, Hash21(cell + 3.3f)));
            emissive = warm * lit * (0.6f + 1.4f * night) * (0.4f + 0.6f * Hash21(cell + 9.1f));
        }
        else
        {
            albedo *= 0.6f;
            rough = 0.9f;
        }
    }
    else if (mode == MAT_PAINT)
    {
        // Base coat with a metallic flake, then a clear coat on top.
        float flake = Hash31(floor(input.localPos * 180.0f));
        metal = extra.x;
        rough = material.y + (flake - 0.5f) * 0.12f * extra.x;
        clearcoat = 1.0f;
    }
    else if (mode == MAT_GLASS)
    {
        albedo = float3(0.02f, 0.025f, 0.03f);
        rough = 0.04f;
        metal = 0.0f;
        float f = pow(1.0f - saturate(dot(N, V)), 4.0f);
        alpha = saturate(tint.a + f * 0.6f);
    }
    else if (mode == MAT_GHOST)
    {
        float rim = pow(1.0f - saturate(dot(N, V)), 2.0f);
        float3 c = tint.rgb * (0.4f + 2.5f * rim);
        float fogG = 1.0f - exp(-dist * skyHorizon.w);
        return float4(lerp(c, fogColor.rgb, fogG), saturate(tint.a * (0.35f + rim)));
    }
    else if (mode == MAT_WATER)
    {
        float2 p = input.worldPos.xz;
        float2 w1 = float2(Noise2(p * 0.08f + time * 0.05f), Noise2(p * 0.08f - time * 0.04f + 13.0f)) - 0.5f;
        float2 w2 = float2(Noise2(p * 0.4f + time * 0.3f), Noise2(p * 0.4f - time * 0.25f + 7.0f)) - 0.5f;
        float2 w3 = float2(Noise2(p * 1.7f + time * 0.9f), Noise2(p * 1.7f - time * 0.8f + 3.0f)) - 0.5f;
        float2 slope = w1 * 0.25f + w2 * 0.18f + w3 * 0.1f;
        N = normalize(float3(slope.x, 1.0f, slope.y));
        albedo = float3(0.005f, 0.015f, 0.02f);
        rough = 0.06f;
        metal = 0.0f;
    }

    // ---- Lighting
    float sh = Shadow(input.worldPos, N);
    float3 L = normalize(sunDir.xyz);
    float3 color = Light(N, V, L, sunColor.rgb * sh, albedo, rough, metal) * specScale;
    // Leaves let a little light through.
    if (sss > 0.0f) color += albedo * sunColor.rgb * sh * sss * saturate(dot(-N, L) * 0.5f + 0.5f) * 0.3f;

    // Sky and ground light (hemisphere), and the sky reflected in shiny surfaces.
    float amb = sunColor.w;
    float3 skyAmb = lerp(groundColor.rgb, lerp(skyHorizon.rgb, skyTop.rgb, 0.4f) * 1.2f, N.y * 0.5f + 0.5f);
    float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metal);
    float nv = saturate(dot(N, V));
    float3 Fenv = f0 + (max(1.0f - rough, f0) - f0) * pow(1.0f - nv, 5.0f);
    color += albedo * (1.0f - metal) * skyAmb * amb * (1.0f - Fenv);
    float3 R = reflect(-V, N);
    float3 env = SkyColor(R, false);
    // Rough surfaces see a blurry, darker sky; anything facing down sees the ground.
    env = lerp(env, skyAmb, saturate(rough * 1.2f));
    env *= saturate(R.y * 3.0f + 0.4f) * 0.85f + 0.15f;
    color += env * Fenv * (1.0f - rough * 0.7f) * amb * (0.5f + 0.5f * sh);
    if (clearcoat > 0.0f)
    {
        // The clear coat: a sharp reflection and highlight over the paint.
        float fc = 0.04f + 0.96f * pow(1.0f - nv, 5.0f);
        float3 Hc = normalize(L + V);
        float specC = D_GGX(saturate(dot(N, Hc)), 0.0025f) * V_Smith(nv + 1e-3f, saturate(dot(N, L)), 0.05f) * 0.04f;
        color = color * (1.0f - fc) + SkyColor(R, true) * fc * amb * 0.9f + sunColor.rgb * specC * saturate(dot(N, L)) * sh;
    }

    // Street lamps (wet roads mirror them).
    int count = (int)params.x;
    for (int i = 0; i < count; ++i)
    {
        float3 d = lightPos[i].xyz - input.worldPos;
        float d2 = dot(d, d);
        float r = lightPos[i].w;
        if (d2 > r * r) continue;
        float dl = sqrt(d2);
        float fall = saturate(1.0f - dl / r);
        fall = fall * fall / (1.0f + d2 * 0.02f);
        color += Light(N, V, d / dl, lightColor[i].rgb * fall * 9.0f, albedo, max(rough, 0.12f), metal);
    }
    // The player's headlights.
    if (headlight.w > 0.0f)
    {
        float3 d = headlight.xyz - input.worldPos;
        float dl = length(d);
        float3 l = d / max(dl, 1e-3f);
        float cone = smoothstep(headDir.w, headDir.w + 0.08f, dot(-l, headDir.xyz));
        float fall = cone / (1.0f + dl * dl * 0.004f) * saturate(1.0f - dl / 110.0f);
        color += Light(N, V, l, float3(1.0f, 0.95f, 0.85f) * headlight.w * fall, albedo, max(rough, 0.15f), metal);
    }

    color += emissive;
    // Water: a little light from below, and the fresnel lift at grazing angles.
    if (mode == MAT_WATER) alpha = 1.0f;

    // Fog: thicker toward the horizon, coloured by the sky in that direction.
    float fog = 1.0f - exp(-dist * skyHorizon.w);
    float3 fogCol = lerp(fogColor.rgb, SkyColor(-V, false), 0.5f);
    color = lerp(color, fogCol, saturate(fog));
    return float4(color, alpha);
}
