// Edge smoothing (FXAA-style) on the tone-mapped image: finds the direction of each edge and
// blends along it, so towers, cables and the tanto stay clean without jagged stair steps.
cbuffer PostConstants : register(b2)
{
    float4 texel;       // xy = 1 / output size
    float4 params;      // x = strength (0 off .. 1), y = sharpen
    float4 unused0;
    float4 unused1;
};

Texture2D ldrTex : register(t0);
SamplerState linearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float Luma(float3 c) { return dot(c, float3(0.299f, 0.587f, 0.114f)); }

float4 main(VSOut input) : SV_TARGET
{
    float2 uv = input.uv;
    float2 rcp = texel.xy;
    float3 rgbM  = ldrTex.SampleLevel(linearClamp, uv, 0).rgb;
    float3 rgbNW = ldrTex.SampleLevel(linearClamp, uv + float2(-1, -1) * rcp, 0).rgb;
    float3 rgbNE = ldrTex.SampleLevel(linearClamp, uv + float2( 1, -1) * rcp, 0).rgb;
    float3 rgbSW = ldrTex.SampleLevel(linearClamp, uv + float2(-1,  1) * rcp, 0).rgb;
    float3 rgbSE = ldrTex.SampleLevel(linearClamp, uv + float2( 1,  1) * rcp, 0).rgb;
    float lM = Luma(rgbM), lNW = Luma(rgbNW), lNE = Luma(rgbNE), lSW = Luma(rgbSW), lSE = Luma(rgbSE);
    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
    float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));

    // Gentle sharpening restores detail the upscale and blur soften.
    float3 sharp = rgbM + (rgbM * 4.0f - rgbNW - rgbNE - rgbSW - rgbSE) * 0.25f * params.y;

    if (lMax - lMin < max(0.0312f, lMax * 0.125f) || params.x <= 0.0f) return float4(saturate(sharp), 1.0f);

    float2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y =  ((lNW + lSW) - (lNE + lSE));
    float reduce = max((lNW + lNE + lSW + lSE) * (0.25f * 0.125f), 1.0f / 128.0f);
    float rcpMin = 1.0f / (min(abs(dir.x), abs(dir.y)) + reduce);
    dir = clamp(dir * rcpMin, -8.0f, 8.0f) * rcp;

    float3 rgbA = 0.5f * (ldrTex.SampleLevel(linearClamp, uv + dir * (1.0f / 3.0f - 0.5f), 0).rgb +
                          ldrTex.SampleLevel(linearClamp, uv + dir * (2.0f / 3.0f - 0.5f), 0).rgb);
    float3 rgbB = rgbA * 0.5f + 0.25f * (ldrTex.SampleLevel(linearClamp, uv + dir * -0.5f, 0).rgb +
                                         ldrTex.SampleLevel(linearClamp, uv + dir * 0.5f, 0).rgb);
    float lB = Luma(rgbB);
    float3 aa = (lB < lMin || lB > lMax) ? rgbA : rgbB;
    return float4(lerp(saturate(sharp), aa, params.x), 1.0f);
}
