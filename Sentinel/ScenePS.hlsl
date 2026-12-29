// Scene pixel shader. Writes linear HDR colour; the composite pass tone maps it.
// material.x picks the surface:
//  0 solid   1 hologram ground   2 harbour water   3 hologram   4 sky   5 emissive
//  6 tower (instanced)   7 light volume   8 XiRo   9 desk surface   10 Vesh tissue
#include "Common.hlsli"

Texture2D baseTexture : register(t0);
Texture2D reflTexture : register(t1);
Texture2D shadowMap   : register(t2);
SamplerState linearSampler : register(s0);
SamplerComparisonState shadowSampler : register(s1);

// Soft shadows: a rotated Poisson disc of comparison taps (16), wider than the old 3x3 box,
// so shadow edges soften like an area light instead of stepping.
static const float2 Poisson[16] =
{
    float2(-0.942f, -0.399f), float2(0.946f, -0.769f), float2(-0.094f, -0.929f), float2(0.345f, 0.294f),
    float2(-0.916f, 0.458f), float2(-0.815f, -0.879f), float2(-0.383f, 0.277f), float2(0.975f, 0.756f),
    float2(0.443f, -0.975f), float2(0.537f, -0.474f), float2(-0.265f, -0.419f), float2(0.792f, 0.191f),
    float2(-0.242f, 0.997f), float2(-0.814f, 0.914f), float2(0.200f, 0.786f), float2(0.144f, -0.141f)
};

float ShadowAt(float3 wp, float3 n)
{
    float4 sp = mul(float4(wp + n * 0.08f, 1.0f), shadowViewProj);
    float3 p = sp.xyz / sp.w;
    float2 uv = float2(p.x * 0.5f + 0.5f, -p.y * 0.5f + 0.5f);
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f || p.z > 1.0f) return 1.0f;
    float texel = sunDir.w;
    float depth = p.z - 0.0012f;
    float a = Hash31(floor(wp * 37.0f)) * 6.2831853f;
    float2x2 rot = float2x2(cos(a), -sin(a), sin(a), cos(a));
    float sum = 0.0f;
    [unroll] for (int i = 0; i < 16; ++i)
        sum += shadowMap.SampleCmpLevelZero(shadowSampler, uv + mul(Poisson[i], rot) * texel * 2.2f, depth);
    return sum / 16.0f;
}

float3 SkyColour(float3 d)
{
    float up = saturate(d.y);
    // Sodium city glow at the horizon fading to a storm-dark zenith.
    float3 horizon = float3(0.55f, 0.24f, 0.10f);
    float3 mid = float3(0.06f, 0.07f, 0.14f);
    float3 zenith = float3(0.01f, 0.012f, 0.03f);
    float3 c = lerp(horizon, mid, saturate(up * 4.0f));
    c = lerp(c, zenith, saturate((up - 0.25f) * 1.6f));

    // Rolling storm clouds lit from below by the city and from above by the lattice.
    float2 cp = d.xz / max(0.08f, d.y + 0.15f);
    float t = camPos.w;
    float clouds = Fbm2(cp * 1.4f + float2(t * 0.02f, t * 0.013f));
    clouds = smoothstep(0.35f, 0.85f, clouds);
    float3 cloudLit = float3(0.16f, 0.11f, 0.12f) + horizon * 0.25f * (1.0f - up);
    c = lerp(c, cloudLit, clouds * 0.85f);

    // The opening: a perfect circle in the clouds straight above, with a gold lattice inside.
    float open = camUp.w;
    float r = length(d.xz) / max(0.05f, d.y);
    float ringR = 0.15f + 0.55f * open;
    float inside = 1.0f - smoothstep(ringR - 0.03f, ringR + 0.03f, r);
    float ring = exp(-abs(r - ringR) * 30.0f) * open;
    float2 lp = d.xz / max(0.05f, d.y) * 14.0f;
    float2 hexA = abs(frac(lp) - 0.5f);
    float2 hexB = abs(frac(lp * float2(0.5f, 0.866f) + 0.5f) - 0.5f);
    float lattice = saturate(1.0f - min(min(hexA.x, hexA.y), min(hexB.x, hexB.y)) * 18.0f);
    float pulse = 0.7f + 0.3f * sin(t * 1.7f - r * 6.0f);
    float3 gold = float3(1.6f, 1.05f, 0.35f);
    c = lerp(c, float3(0.05f, 0.035f, 0.01f), inside * open);
    c += gold * (lattice * inside * open * pulse * 0.9f + ring * 2.5f);
    c += gold * 0.25f * open * exp(-r * 1.5f) * (1.0f - clouds * 0.6f);

    // Lightning lights the whole sky for a moment.
    c += float3(0.55f, 0.6f, 0.85f) * frameParams.z * (0.4f + clouds);
    return c;
}

// Cheap sky for reflections in glass and metal (no clouds).
float3 SkyReflect(float3 d)
{
    float up = saturate(d.y);
    float3 c = lerp(float3(0.5f, 0.22f, 0.09f), float3(0.03f, 0.035f, 0.07f), saturate(up * 3.0f));
    c += float3(1.2f, 0.8f, 0.3f) * camUp.w * pow(up, 8.0f) * 0.6f;
    return c + float3(0.55f, 0.6f, 0.85f) * frameParams.z;
}

float3 Ambient(float3 n)
{
    // Warm city bounce from below, cool storm light from above.
    float3 skyAmb = float3(0.10f, 0.12f, 0.20f);
    float3 groundAmb = float3(0.16f, 0.09f, 0.05f);
    return lerp(groundAmb, skyAmb, n.y * 0.5f + 0.5f) * (1.0f + frameParams.z * 3.0f);
}

// ---- Physically based shading (GGX microfacets, Smith visibility, Schlick Fresnel) with
// image-based ambient light from the sky: the same model film-style engines use.
float D_GGX(float nh, float a)
{
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0f) + 1.0f;
    return a2 / (3.14159265f * d * d + 1e-5f);
}

float V_Smith(float nv, float nl, float a)
{
    float k = a * 0.5f;
    return 0.25f / ((nl * (1.0f - k) + k) * (nv * (1.0f - k) + k) + 1e-5f);
}

float3 F_Schlick(float3 f0, float vh)
{
    return f0 + (1.0f - f0) * pow(1.0f - vh, 5.0f);
}

// Split-sum environment BRDF, analytic fit (how much of the reflected sky reaches the eye).
float3 EnvBRDF(float3 f0, float rough, float nv)
{
    const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
    float4 r = rough * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28f * nv)) * r.x + r.y;
    float2 ab = float2(-1.04f, 1.04f) * a004 + r.zw;
    return f0 * ab.x + ab.y;
}

float3 ShadePBR(float3 albedo, float3 n, float3 wp, float rough, float metal, float specScale, float shadow)
{
    float3 v = normalize(camPos.xyz - wp);
    float nv = saturate(dot(n, v)) + 1e-4f;
    rough = clamp(rough, 0.04f, 1.0f);
    float a = rough * rough;
    float3 f0 = lerp(float3(0.04f, 0.04f, 0.04f) * (0.5f + specScale), albedo, metal);
    float3 diffuse = albedo * (1.0f - metal);

    // Key light (the projector above the desk).
    float3 l = normalize(sunDir.xyz);
    float3 h = normalize(l + v);
    float nl = saturate(dot(n, l));
    float nh = saturate(dot(n, h));
    float vh = saturate(dot(v, h));
    float3 F = F_Schlick(f0, vh);
    float3 spec = D_GGX(nh, a) * V_Smith(nv, nl, a) * F * 3.14159265f;
    float3 c = (diffuse * (1.0f - F) + spec) * nl * sunColor.rgb * shadow;

    // Ambient: sky and city bounce for diffuse, the reflected sky for specular.
    float3 r = reflect(-v, n);
    float3 env = lerp(SkyReflect(r), Ambient(r) * 1.6f, rough * rough);
    float specOcc = saturate(0.35f + 0.65f * shadow + nv);
    c += diffuse * Ambient(n) * sunColor.w + env * EnvBRDF(f0, rough, nv) * specOcc * (0.6f + 0.4f * specScale);

    int count = (int)camRight.w;
    [unroll] for (int i = 0; i < 8; ++i)
    {
        if (i < count)
        {
            float3 d = lightPos[i].xyz - wp;
            float dist = length(d);
            float att = saturate(1.0f - dist / lightPos[i].w);
            att *= att;
            float3 ld = d / max(dist, 0.001f);
            float pl = saturate(dot(n, ld));
            float wrap = saturate(dot(n, ld) * 0.85f + 0.15f);
            float3 hh = normalize(ld + v);
            float3 pf = F_Schlick(f0, saturate(dot(v, hh)));
            float3 ps = D_GGX(saturate(dot(n, hh)), a) * V_Smith(nv, pl, a) * pf * 3.14159265f * pl;
            c += (diffuse * wrap + ps) * lightColor[i].rgb * att;
        }
    }
    return min(c, 60.0f);
}

// The older Blinn-Phong inputs mapped onto the physical model: shininess becomes roughness.
float3 Shade(float3 albedo, float3 n, float3 wp, float spec, float shininess, float shadow)
{
    float rough = sqrt(2.0f / (shininess + 2.0f));
    return ShadePBR(albedo, n, wp, rough, 0.0f, spec, shadow);
}

float3 ApplyFog(float3 c, float3 wp)
{
    float dist = length(wp - camPos.xyz);
    float heightFade = exp(-max(0.0f, wp.y) * 0.012f);
    float fog = saturate(1.0f - exp(-dist * fogColor.w * (0.6f + 0.8f * heightFade)));
    float3 fc = fogColor.rgb * (1.0f + frameParams.z * 4.0f);
    return lerp(c, fc, fog);
}

float3 Reflection(float3 wp, float2 distort)
{
    float4 rp = mul(float4(wp, 1.0f), reflViewProj);
    float2 uv = float2(rp.x / rp.w * 0.5f + 0.5f, -rp.y / rp.w * 0.5f + 0.5f) + distort;
    uv = saturate(uv);
    return reflTexture.SampleLevel(linearSampler, uv, 0).rgb;
}

float RainRipples(float2 p, float t)
{
    float2 cell = floor(p);
    float2 f = frac(p) - 0.5f;
    float seed = Hash21(cell);
    float phase = frac(t * 0.9f + seed);
    float r = length(f + (float2(Hash21(cell + 3.1f), Hash21(cell + 7.7f)) - 0.5f) * 0.5f);
    float ring = exp(-abs(r - phase * 0.45f) * 40.0f) * (1.0f - phase);
    return ring;
}

float4 main(VSOut input) : SV_TARGET
{
    float mode = material.x;
    float3 texel = baseTexture.Sample(linearSampler, input.uv).rgb;   // sampled outside the branches
    float3 n = normalize(input.normal);
    float3 wp = input.worldPos;
    float t = camPos.w;

    if (frameParams.x > 0.5f && wp.y < frameParams.y - 0.05f) discard;   // below the mirror

    float3 v = normalize(camPos.xyz - wp);
    float ndv = abs(dot(n, v));

    // ---- Sky dome
    if (mode > 3.5f && mode < 4.5f)
    {
        float3 d = normalize(wp - camPos.xyz);
        return float4(SkyColour(d), 1.0f);
    }

    // ---- Emissive
    if (mode > 4.5f && mode < 5.5f)
    {
        float flicker = 1.0f + extra.x * 0.25f * sin(t * 13.0f + wp.x * 2.0f);
        return float4(tint.rgb * tint.a * flicker, material.w);
    }

    // ---- Light volume (additive): soft cone of light with drifting dust.
    if (mode > 6.5f && mode < 7.5f)
    {
        float edge = pow(ndv, 2.0f);
        float along = saturate(0.5f - input.localPos.y);            // 0 at the top, 1 at the bottom
        float dust = 0.6f + 0.4f * Noise3(wp * 0.35f + float3(0, -t * 0.8f, t * 0.2f));
        float rain = 0.85f + 0.15f * Noise3(float3(wp.x * 3.0f, wp.y * 0.4f + t * 12.0f, wp.z * 3.0f));
        float fade = lerp(1.0f, 0.25f, along);
        return float4(tint.rgb * tint.a * edge * dust * rain * fade, 1.0f);
    }

    // ---- Hologram (see-through, rim lit, scan lines)
    if (mode > 2.5f && mode < 3.5f)
    {
        float rim = pow(1.0f - ndv, 2.0f);
        float scan = 0.7f + 0.3f * sin(wp.y * 24.0f - t * 4.0f);
        float flick = 0.93f + 0.07f * sin(t * 21.0f + wp.x * 3.0f);
        float3 c = tint.rgb * (0.35f + 1.8f * rim) * scan * flick + tint.rgb * tint.a;
        float a = saturate((0.18f + 0.7f * rim + 0.1f * scan) * material.w);
        c = ApplyFog(c, wp);
        return float4(c, a);
    }

    // ---- Vesh tissue: wet, translucent gold-amber shell with veins and a pulsing core.
    if (mode > 9.5f && mode < 10.5f)
    {
        float3 lp = input.localPos * 3.0f;
        float veins = 1.0f - smoothstep(0.0f, 0.05f, abs(Noise3(lp + t * 0.3f) - 0.5f));
        float vn = Noise3(lp * 2.0f + float3(0, t * 0.5f, 0));
        float rim = pow(1.0f - ndv, 3.0f);
        float pulse = 0.6f + 0.4f * sin(t * 4.0f + extra.x * 6.28f);
        float3 l = normalize(sunDir.xyz);
        float3 h = normalize(l + v);
        float wet = pow(saturate(dot(n, h)), 90.0f) * 2.5f;
        float3 inner = float3(1.4f, 0.75f, 0.12f) * (0.35f + 0.65f * pulse) * (1.0f - rim);
        float3 shell = tint.rgb * (0.25f + 0.75f * vn);
        float3 c = shell * Ambient(n) * 2.0f + inner * (0.4f + veins) + float3(1, 0.95f, 0.8f) * (wet + rim * 0.6f);
        c += tint.rgb * tint.a;
        float a = saturate((0.55f + 0.4f * rim) * material.w);
        c = ApplyFog(c, wp);
        return float4(c, a);
    }

    float shadow = ShadowAt(wp, n);

    // ---- Harbour water
    if (mode > 1.5f && mode < 2.5f)
    {
        float2 p = wp.xz;
        float3 wn = float3(0, 1, 0);
        wn.x += 0.06f * sin(p.x * 0.7f + t * 1.1f) + 0.04f * sin(p.x * 1.9f - p.y * 0.8f + t * 1.7f);
        wn.z += 0.05f * sin(p.y * 0.9f + t * 1.3f) + 0.03f * sin(p.y * 2.3f + p.x * 0.6f - t * 2.1f);
        float ripple = RainRipples(p * 1.6f, t) + RainRipples(p * 2.3f + 5.0f, t * 1.2f);
        wn.xz += ripple * 0.15f * frameParams.w;
        wn = normalize(wn);
        float wdv = saturate(dot(wn, v));
        float fresnel = 0.02f + 0.98f * pow(1.0f - wdv, 5.0f);
        float3 refl = Reflection(wp, wn.xz * 0.04f);
        float3 deep = float3(0.004f, 0.02f, 0.028f) + tint.rgb * 0.05f;
        float3 l = normalize(sunDir.xyz);
        float spec = pow(saturate(dot(wn, normalize(l + v))), 220.0f) * 3.0f * shadow;
        float3 c = lerp(deep, refl, saturate(fresnel * 1.4f + 0.12f)) + spec * sunColor.rgb;
        // Vesh strands sinking into the water glow from below.
        float strands = smoothstep(0.82f, 1.0f, Noise2(p * 0.15f + t * 0.05f)) * extra.x;
        c += float3(1.2f, 0.7f, 0.15f) * strands * 0.6f;
        return float4(ApplyFog(c, wp), 1.0f);
    }

    // ---- Hologram ground: the projected city floor, wet with rain.
    if (mode > 0.5f && mode < 1.5f)
    {
        float2 p = wp.xz;
        float3 base = float3(0.035f, 0.04f, 0.05f);
        // Streets every 14 m with lane paint, plazas lighter.
        float2 road = abs(frac(p / 14.0f) - 0.5f) * 14.0f;
        float street = 1.0f - step(2.6f, min(road.x, road.y));
        base = lerp(base, float3(0.018f, 0.02f, 0.024f), street);
        float lane = street * (1.0f - step(0.08f, min(abs(road.x - 0.0f), abs(road.y - 0.0f)))) * step(0.5f, frac((p.x + p.y) * 0.25f));
        base += float3(0.6f, 0.45f, 0.1f) * lane * 0.25f;
        // The projector's pixel grid shows faintly: this is a desk-top hologram.
        float2 px = abs(frac(p * 2.0f) - 0.5f);
        float grid = step(0.47f, max(px.x, px.y));
        float3 glow = float3(0.0f, 0.55f, 0.75f) * grid * 0.05f;

        // Puddles: noise mask, rain ripples, mirror reflections.
        float puddle = smoothstep(0.48f, 0.62f, Fbm2(p * 0.18f)) * frameParams.w;
        float ripple = RainRipples(p * 2.0f, t);
        float3 rn = normalize(float3(ripple * 0.3f, 1.0f, ripple * 0.2f));
        float fresnel = 0.04f + 0.96f * pow(1.0f - saturate(dot(rn, v)), 5.0f);
        float3 refl = Reflection(wp, rn.xz * 0.02f);
        float3 c = Shade(base * tint.rgb, n, wp, 0.4f + puddle, 40.0f + 160.0f * puddle, shadow);
        c = lerp(c, refl, saturate(puddle * (0.35f + fresnel)));
        c += glow * (1.0f + effects.w * 4.0f);
        // Resonance Scan sweeps across the ground.
        float sweep = exp(-abs(frac(length(p - camPos.xz) * 0.03f - t * 0.6f) - 0.5f) * 40.0f) * effects.w;
        c += float3(0.1f, 0.8f, 1.0f) * sweep * 0.6f;
        return float4(ApplyFog(c, wp), 1.0f);
    }

    // ---- Desk surface: matte neutral-grey projection board around the field.
    if (mode > 8.5f && mode < 9.5f)
    {
        float2 p = wp.xz;
        float grain = Noise2(p * 3.0f) * 0.03f;
        float3 base = float3(0.22f, 0.225f, 0.23f) * tint.rgb + grain;
        float puddle = smoothstep(0.55f, 0.7f, Fbm2(p * 0.08f)) * frameParams.w;
        float3 refl = Reflection(wp, float2(0, 0));
        float3 c = Shade(base, n, wp, 0.25f + puddle, 30.0f + 100.0f * puddle, shadow);
        c = lerp(c, refl, puddle * 0.45f);
        return float4(ApplyFog(c, wp), 1.0f);
    }

    // ---- City towers: dark facades with windows, neon edges and roof lights.
    if (mode > 5.5f && mode < 6.5f)
    {
        float seed = input.inst.w;
        float3 facade = input.inst.rgb;
        float3 c;
        if (abs(n.y) > 0.5f)
        {
            float roofLight = step(0.8f, Hash11(seed * 91.0f)) * (0.5f + 0.5f * sin(t * 3.0f + seed * 40.0f));
            c = Shade(facade * 0.6f, n, wp, 0.3f, 30.0f, shadow) + float3(1.4f, 0.1f, 0.1f) * roofLight * 0.3f;
        }
        else
        {
            float u = abs(n.x) > 0.5f ? wp.z : wp.x;
            float floorH = 3.2f;
            float colW = 2.2f + Hash11(seed * 13.0f) * 1.2f;
            float2 cell = float2(floor(u / colW), floor(wp.y / floorH));
            float2 f = float2(frac(u / colW), frac(wp.y / floorH));
            float window = step(0.16f, f.x) * step(f.x, 0.84f) * step(0.22f, f.y) * step(f.y, 0.8f);
            float occupancy = 0.35f + 0.4f * Hash11(seed * 7.0f);
            float on = step(1.0f - occupancy, Hash21(cell + seed * 17.0f));
            float flick = step(0.995f, Hash21(cell + floor(t * 2.0f))) * 0.6f;
            float warm = Hash21(cell * 1.3f + seed);
            float3 lightCol = warm > 0.7f ? float3(0.75f, 0.9f, 1.2f) : (warm > 0.15f ? float3(1.3f, 0.85f, 0.45f) : float3(1.2f, 0.4f, 0.9f));
            float3 emissive = lightCol * window * saturate(on - flick) * (0.6f + 0.6f * Hash21(cell + 2.0f));
            float glassSpec = window * 0.9f + 0.15f;
            c = Shade(facade, n, wp, glassSpec, 120.0f, shadow) + emissive * 1.4f;
            // Neon strip down one edge of some towers.
            float neonOn = step(0.62f, Hash11(seed * 3.0f));
            float edgeDist = abs(frac(input.localPos.x + 0.5f) - 0.5f) < 0.02f || abs(frac(input.localPos.z + 0.5f) - 0.5f) < 0.02f ? 1.0f : 0.0f;
            float3 neonCol = Hash11(seed * 5.0f) > 0.5f ? float3(0.1f, 0.9f, 1.4f) : float3(1.5f, 0.15f, 0.8f);
            c += neonCol * neonOn * edgeDist * 2.5f * (0.85f + 0.15f * sin(t * 8.0f + seed));
            // Reflections of the sky in the glass.
            c += SkyReflect(reflect(-v, n)) * window * 0.25f;
        }
        return float4(ApplyFog(c, wp), 1.0f);
    }

    // ---- XiRo: skin texture, polished highlights; see-through silver under Mirror Veil.
    if (mode > 7.5f && mode < 8.5f)
    {
        // XiRo's shell: painted metal, polished; reflections come from the physical model.
        // In first person his body is drawn from the waist down: extra.z cuts off everything above it.
        if (extra.z > 0.0f && input.localPos.y > extra.z) discard;
        float3 albedo = tint.rgb * texel;
        float paint = saturate(dot(texel, float3(0.3f, 0.59f, 0.11f)) * 1.4f);
        float3 c = ShadePBR(albedo, n, wp, lerp(0.22f, 0.32f, paint), lerp(0.85f, 0.35f, paint), 0.9f, shadow) + albedo * tint.a;
        float veil = extra.y;
        float rim = pow(1.0f - ndv, 2.0f);
        float shimmer = 0.5f + 0.5f * sin(wp.y * 40.0f + t * 9.0f);
        float3 silver = float3(0.75f, 0.85f, 1.0f) * (0.08f + rim * 1.6f) * (0.7f + 0.3f * shimmer);
        c = lerp(c, silver, veil);
        float a = lerp(1.0f, 0.22f + rim * 0.5f, veil);
        return float4(ApplyFog(c, wp), a);
    }

    // ---- Solid (default)
    {
        float3 albedo = tint.rgb * texel;
        float rough = sqrt(2.0f / (max(4.0f, material.z) + 2.0f));
        float metal = saturate((material.y - 0.7f) * 3.3f);   // highly specular props are metal (cranes, the tanto, desk frame)
        float3 c = ShadePBR(albedo, n, wp, rough, metal, material.y, shadow) + albedo * tint.a;
        return float4(ApplyFog(c, wp), material.w);
    }
}
