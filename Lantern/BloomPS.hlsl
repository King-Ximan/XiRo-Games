// Bloom: bright pass with a soft knee (params.w = 1) or a 9-tap Gaussian blur in one direction.
cbuffer PostConstants : register(b2)
{
    float4 texelDir;    // xy = source texel size, zw = blur direction
    float4 params;      // x = threshold, y = knee, z = uv scale x, w = 1 for bright pass
    float4 params2;     // x = uv scale y
    float4 unused;
};

Texture2D source : register(t0);
SamplerState linearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(VSOut input) : SV_TARGET
{
    if (params.w > 0.5f)
    {
        float2 uv = input.uv * float2(params.z, params2.x);
        float2 o = texelDir.xy;
        float3 c = source.SampleLevel(linearClamp, uv + float2(-o.x, -o.y), 0).rgb
                 + source.SampleLevel(linearClamp, uv + float2( o.x, -o.y), 0).rgb
                 + source.SampleLevel(linearClamp, uv + float2(-o.x,  o.y), 0).rgb
                 + source.SampleLevel(linearClamp, uv + float2( o.x,  o.y), 0).rgb;
        c *= 0.25f;
        float lum = max(c.r, max(c.g, c.b));
        float soft = clamp(lum - params.x + params.y, 0.0f, 2.0f * params.y);
        soft = soft * soft / (4.0f * params.y + 1e-4f);
        float contrib = max(soft, lum - params.x) / max(lum, 1e-4f);
        return float4(min(c * contrib, 40.0f), 1.0f);
    }

    static const float w[5] = { 0.2270270270f, 0.1945945946f, 0.1216216216f, 0.0540540541f, 0.0162162162f };
    float2 stepUv = texelDir.xy * texelDir.zw;
    float3 sum = source.SampleLevel(linearClamp, input.uv, 0).rgb * w[0];
    [unroll] for (int i = 1; i < 5; ++i)
    {
        sum += source.SampleLevel(linearClamp, input.uv + stepUv * i * 1.4f, 0).rgb * w[i];
        sum += source.SampleLevel(linearClamp, input.uv - stepUv * i * 1.4f, 0).rgb * w[i];
    }
    return float4(sum, 1.0f);
}
