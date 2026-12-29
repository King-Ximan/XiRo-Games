// XiWorld final pass: HDR scene + bloom, filmic tone curve, a touch of colour grading, vignette,
// back to display gamma, with a little dither so gradients don't band.
cbuffer PostConstants : register(b0)
{
    float4 texel;
    float4 extra;   // x bloom strength, y exposure, z vignette, w time
};
Texture2D scene : register(t0);
Texture2D bloom : register(t1);
SamplerState linearClamp : register(s0);
struct PSIn { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };

// Linear up to 0.7, then a smooth shoulder to white: highlights roll off like film while
// mid-tones keep their colour.
float3 Shoulder(float3 x)
{
    const float k = 0.7f;
    float3 over = max(x - k, 0.0f);
    return min(x, k) + (1.0f - k) * (1.0f - exp(-over / (1.0f - k)));
}

float4 main(PSIn i) : SV_TARGET
{
    float4 s = scene.Sample(linearClamp, i.uv);
    float3 c = s.rgb;
    c += bloom.Sample(linearClamp, i.uv).rgb * extra.x;
    c *= extra.y;
    c = Shoulder(c);
    // Gentle grade: a little more saturation, cool shadows.
    float l = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    c = lerp(float3(l, l, l), c, 1.08f);
    c += float3(-0.004f, 0.0f, 0.008f) * (1.0f - saturate(l * 4.0f));
    // Vignette around each eye's picture (texel.z: 0 full screen, 1 side-by-side, 2 top/bottom).
    float2 e = i.uv;
    if (texel.z > 1.5f) e.y = frac(e.y * 2.0f);
    else if (texel.z > 0.5f) e.x = frac(e.x * 2.0f);
    // Green screen (texel.w = 1): where nothing solid was drawn (alpha 0), pure green for chroma
    // keying in OBS, with holograms added on top. No vignette or dither there, so the
    // green stays one flat colour.
    if (texel.w > 0.5f && s.a < 0.5f)
        return float4(saturate(float3(0.0f, 1.0f, 0.0f) + pow(saturate(c), 1.0f / 2.2f)), 1.0f);
    float2 v = e * 2.0f - 1.0f;
    c *= 1.0f - extra.z * saturate(dot(v, v) * 0.5f);
    c = pow(saturate(c), 1.0f / 2.2f);
    float noise = frac(sin(dot(i.pos.xy + extra.w, float2(12.9898f, 78.233f))) * 43758.5453f);
    c += (noise - 0.5f) / 255.0f;
    return float4(c, 1.0f);
}
