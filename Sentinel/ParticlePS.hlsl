// Particle pixel shader. Additive particles return colour * alpha in rgb.
#include "Common.hlsli"

struct PSIn
{
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float4 color : TEXCOORD1;
    float  kind  : TEXCOORD2;
    float3 wp    : TEXCOORD3;
};

float4 main(PSIn input) : SV_TARGET
{
    float r = length(input.uv);
    float k = input.kind;
    if (k > 1.5f && k < 2.5f)
    {
        // Ichor pool: glossy gold with a darker rim and wobbly edge.
        float edge = 0.75f + 0.25f * Noise2(input.uv * 3.0f + input.color.a * 10.0f);
        float a = 1.0f - smoothstep(edge - 0.15f, edge, r);
        float3 v = normalize(camPos.xyz - input.wp);
        float spec = pow(saturate(v.y), 6.0f) * 0.6f;
        float3 c = input.color.rgb * (0.6f + 0.4f * (1.0f - r)) + spec;
        return float4(c, a * 0.9f);
    }
    if (k > 2.5f && k < 3.5f)
    {
        // Smoke: a soft dark puff, alpha blended.
        float a = exp(-r * r * 2.5f) * (1.0f - smoothstep(0.85f, 1.0f, r)) * input.color.a;
        return float4(input.color.rgb, a);
    }
    if (k > 3.5f)
    {
        // Paper lantern: warm rounded box with a bright centre.
        float2 q = abs(input.uv) * float2(1.25f, 1.0f);
        float box = 1.0f - smoothstep(0.7f, 1.0f, max(q.x, q.y));
        float core = exp(-r * r * 3.0f);
        float flicker = 0.85f + 0.15f * sin(camPos.w * 9.0f + input.color.a * 60.0f);
        return float4(input.color.rgb * (box * 0.6f + core * 1.4f) * flicker, 1.0f);
    }
    if (k > 0.5f)
    {
        float a = (1.0f - smoothstep(0.0f, 1.0f, abs(input.uv.x))) * (1.0f - smoothstep(0.6f, 1.0f, abs(input.uv.y)));
        return float4(input.color.rgb * a * input.color.a, 1.0f);
    }
    float glow = exp(-r * r * 4.0f);
    return float4(input.color.rgb * glow * input.color.a, 1.0f);
}
