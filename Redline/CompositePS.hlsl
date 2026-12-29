// XiRo: Redline - final image: HDR scene, bloom, a speed blur toward the edges at high speed,
// filmic tone mapping, a light grade, vignette and fades. Writes to the edge-smoothing pass.
cbuffer CompositeConstants : register(b2)
{
    float4 uvScale;     // xy = part of the HDR target in use, z = stereo mode (0 mono, 1 SBS, 2 TB), w = time
    float4 grade;       // x = exposure, y = bloom strength, z = fade to black, w = menu dim
    float4 extra;       // x = speed blur, y = vignette, z = saturation, w = impact flash
    float4 unused0;
    float4 unused1;
    float4 unused2;
};

Texture2D hdrTex  : register(t0);
Texture2D bloomA  : register(t1);
Texture2D bloomB  : register(t2);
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

float4 main(VSOut input) : SV_TARGET
{
    float2 uv = input.uv;
    // Per-eye coordinates, so the blur and vignette centre on each eye.
    float2 eyeUv = uv;
    float2 eyeScale = float2(1.0f, 1.0f);
    if (uvScale.z > 0.5f && uvScale.z < 1.5f) { eyeUv.x = frac(uv.x * 2.0f); eyeScale.x = 0.5f; }
    if (uvScale.z > 1.5f) { eyeUv.y = frac(uv.y * 2.0f); eyeScale.y = 0.5f; }
    float2 centred = eyeUv - 0.5f;
    float r2 = dot(centred, centred);

    float3 c = hdrTex.SampleLevel(linearClamp, uv * uvScale.xy, 0).rgb;
    // Speed: the picture streaks outward from the centre, more toward the edges.
    if (extra.x > 0.001f)
    {
        float2 dir = -centred * eyeScale * extra.x * saturate(r2 * 4.0f) * 0.06f;
        float jitter = Hash(uv * 517.0f + uvScale.w);
        float3 acc = c;
        [unroll] for (int i = 1; i < 6; ++i)
            acc += hdrTex.SampleLevel(linearClamp, (uv + dir * (i + jitter)) * uvScale.xy, 0).rgb;
        c = acc / 6.0f;
    }

    float3 bloom = bloomA.SampleLevel(linearClamp, uv, 0).rgb * 0.6f + bloomB.SampleLevel(linearClamp, uv, 0).rgb * 0.8f;
    c += bloom * grade.y;
    c += extra.w * float3(1.0f, 0.95f, 0.9f) * 0.4f;

    c *= grade.x;
    c = Aces(c * 0.92f);
    float gl = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    c = lerp(float3(gl, gl, gl), c, extra.z);
    // Cool shadows, warm highlights.
    c += float3(-0.004f, 0.0f, 0.01f) * (1.0f - gl) + float3(0.01f, 0.004f, -0.008f) * gl;

    c *= 1.0f - r2 * extra.y;
    c += (Hash(uv * 1000.0f + uvScale.w) - 0.5f) * 0.012f;
    c = pow(saturate(c), 1.0f / 2.2f);
    c *= 1.0f - grade.w * 0.6f;
    c *= 1.0f - grade.z;
    return float4(saturate(c), 1.0f);
}
