// XiWorld bloom: bright-pass downsample (mode 0), plain downsample (1), separable blur (2 across, 3 down).
cbuffer PostConstants : register(b0)
{
    float4 texel;   // xy = 1 / source size, z = mode, w = threshold
    float4 extra;   // x bloom strength, y exposure, z vignette, w time
};
Texture2D source : register(t0);
SamplerState linearClamp : register(s0);
struct PSIn { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };

float4 main(PSIn i) : SV_TARGET
{
    float2 t = texel.xy;
    if (texel.z < 1.5f)
    {
        // Four bilinear taps = a 4x4 box.
        float3 c = source.Sample(linearClamp, i.uv + t * float2(-1, -1)).rgb + source.Sample(linearClamp, i.uv + t * float2(1, -1)).rgb +
                   source.Sample(linearClamp, i.uv + t * float2(-1, 1)).rgb + source.Sample(linearClamp, i.uv + t * float2(1, 1)).rgb;
        c *= 0.25f;
        if (texel.z < 0.5f)
        {
            // Keep only what's brighter than the threshold, with a soft knee.
            float l = max(c.r, max(c.g, c.b));
            float knee = 0.5f;
            float soft = clamp(l - texel.w + knee, 0.0f, 2.0f * knee);
            soft = soft * soft / (4.0f * knee + 1e-4f);
            float contrib = max(soft, l - texel.w) / max(l, 1e-4f);
            c *= contrib;
        }
        return float4(c, 1.0f);
    }
    float2 dir = texel.z < 2.5f ? float2(t.x, 0.0f) : float2(0.0f, t.y);
    static const float w[5] = { 0.2270270f, 0.1945946f, 0.1216216f, 0.0540540f, 0.0162162f };
    float3 c = source.Sample(linearClamp, i.uv).rgb * w[0];
    [unroll] for (int k = 1; k < 5; ++k)
    {
        c += source.Sample(linearClamp, i.uv + dir * (k * 1.5f)).rgb * w[k];
        c += source.Sample(linearClamp, i.uv - dir * (k * 1.5f)).rgb * w[k];
    }
    return float4(c, 1.0f);
}
