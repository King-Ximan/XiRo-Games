// Final image: HDR scene with ambient occlusion and light shafts, bloom, ability looks, filmic
// tone mapping and grade, vignette, grain, fades. Writes to the edge-smoothing pass.
cbuffer CompositeConstants : register(b2)
{
    float4 uvScale;     // xy = part of the HDR target in use, z = stereo mode (0 mono, 1 SBS, 2 TB), w = time
    float4 effects;     // x = Foresight, y = Mirror Veil, z = Overclock, w = Resonance Scan
    float4 grade;       // x = exposure, y = bloom strength, z = fade to black, w = damage flash
    float4 extra;       // x = lightning, y = chromatic aberration, z = grain, w = title dim
    float4 shafts;      // xy = light position on screen (centre eye uv), z = strength, w = 1 if on screen
    float4 aoParams;    // x = strength, yz = AO texel size, w = 1 when AO is on
};

Texture2D hdrTex   : register(t0);
Texture2D bloomA   : register(t1);
Texture2D bloomB   : register(t2);
Texture2D aoTex    : register(t3);
SamplerState linearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float3 Aces(float3 x)
{
    const float a = 2.51f, b = 0.03f, c = 2.43f, d = 0.59f, e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float Hash(float2 p) { return frac(sin(dot(p, float2(12.9898f, 78.233f))) * 43758.5453f); }

// Filmic curve with a toe and a long shoulder (close to what film-style engines ship), then ACES.
float3 Filmic(float3 x)
{
    float3 a = Aces(x * 0.92f);
    float3 toe = a * a * (3.0f - 2.0f * a);
    return lerp(a, toe, 0.18f);
}

float4 main(VSOut input) : SV_TARGET
{
    float2 uv = input.uv;
    // Per-eye coordinates so vignette and lens effects centre on each eye.
    float2 eyeUv = uv;
    if (uvScale.z > 0.5f && uvScale.z < 1.5f) eyeUv.x = frac(uv.x * 2.0f);
    if (uvScale.z > 1.5f) eyeUv.y = frac(uv.y * 2.0f);
    float2 centred = eyeUv - 0.5f;
    float r2 = dot(centred, centred);

    // Chromatic aberration grows toward the edges (stronger during Foresight).
    float ca = (extra.y + effects.x * 0.004f) * r2;
    float2 dir = centred * ca;
    if (uvScale.z > 0.5f && uvScale.z < 1.5f) dir.x *= 0.5f;
    if (uvScale.z > 1.5f) dir.y *= 0.5f;
    float2 suv = uv * uvScale.xy;
    float3 c;
    c.r = hdrTex.SampleLevel(linearClamp, (uv - dir) * uvScale.xy, 0).r;
    c.g = hdrTex.SampleLevel(linearClamp, suv, 0).g;
    c.b = hdrTex.SampleLevel(linearClamp, (uv + dir) * uvScale.xy, 0).b;

    // Ambient occlusion: darkens creases and contacts, but not lights, neon or the sky.
    if (aoParams.w > 0.5f)
    {
        float2 o = aoParams.yz;
        float ao = 0.25f * (aoTex.SampleLevel(linearClamp, uv + float2(-o.x, -o.y), 0).r + aoTex.SampleLevel(linearClamp, uv + float2(o.x, -o.y), 0).r +
                            aoTex.SampleLevel(linearClamp, uv + float2(-o.x, o.y), 0).r + aoTex.SampleLevel(linearClamp, uv + float2(o.x, o.y), 0).r);
        float bright = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
        c *= lerp(1.0f, ao, aoParams.x * saturate(1.2f - bright * 0.6f));
    }

    float3 bloom = bloomA.SampleLevel(linearClamp, uv, 0).rgb * 0.65f + bloomB.SampleLevel(linearClamp, uv, 0).rgb * 0.8f;
    c += bloom * grade.y;

    // Light shafts: bright sky and the projector light streak toward the camera through rain and fog.
    if (shafts.z > 0.001f)
    {
        float2 lightUv = shafts.xy;
        if (uvScale.z > 0.5f && uvScale.z < 1.5f) lightUv.x = (floor(uv.x * 2.0f) + shafts.x) * 0.5f;
        if (uvScale.z > 1.5f) lightUv.y = (floor(uv.y * 2.0f) + shafts.y) * 0.5f;
        float2 delta = (lightUv - uv) / 20.0f * 0.85f;
        float2 suvS = uv;
        float decay = 1.0f;
        float3 rays = 0.0f;
        float jitter = Hash(uv * 731.0f + uvScale.w);
        suvS += delta * jitter;
        [unroll] for (int i = 0; i < 20; ++i)
        {
            suvS += delta;
            rays += bloomA.SampleLevel(linearClamp, suvS, 0).rgb * decay;
            decay *= 0.93f;
        }
        c += rays * (shafts.z / 20.0f) * float3(1.0f, 0.92f, 0.8f);
    }

    float lum = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    // Foresight: time thickens. Cold, desaturated, with a cyan edge.
    float3 fs = lerp(float3(lum, lum, lum), c, 0.35f) * float3(0.8f, 1.0f, 1.15f);
    fs += float3(0.0f, 0.35f, 0.5f) * r2 * 1.5f;
    c = lerp(c, fs, effects.x);
    // Mirror Veil: the world goes silver.
    float3 veil = float3(lum, lum, lum) * float3(0.95f, 1.0f, 1.1f) * 1.1f;
    c = lerp(c, veil, effects.y * 0.75f);
    // Overclock: the core blazes gold.
    c = lerp(c, c * float3(1.25f, 1.05f, 0.7f) + float3(0.08f, 0.05f, 0.0f), effects.z);
    // Resonance Scan: faint cyan visor tint with scanlines.
    float scan = 0.92f + 0.08f * sin(eyeUv.y * 900.0f + uvScale.w * 20.0f);
    c = lerp(c, c * float3(0.75f, 1.05f, 1.2f) * scan, effects.w * 0.6f);

    c *= grade.x;
    c = Filmic(c);
    // Grade: cool shadows, warm highlights, a touch more saturation (the neon-noir look).
    float gl = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    c = lerp(float3(gl, gl, gl), c, 1.08f);
    c += float3(-0.006f, 0.0f, 0.012f) * (1.0f - gl) + float3(0.012f, 0.004f, -0.01f) * gl;

    // Damage: red edges.
    c = lerp(c, float3(0.6f, 0.02f, 0.02f), saturate(grade.w * r2 * 3.0f));
    // Vignette and grain.
    c *= 1.0f - r2 * 0.55f;
    c += (Hash(uv * 1000.0f + uvScale.w) - 0.5f) * extra.z;
    c = pow(saturate(c), 1.0f / 2.2f);
    c *= 1.0f - extra.w * 0.55f;
    c *= 1.0f - grade.z;
    return float4(saturate(c), 1.0f);
}
