// XiWorld 1.37 - PC headset: copies the HUD panel (menus and the readout, drawn by Direct2D) into
// the headset's own picture. When the headset takes sRGB colour the GPU encodes it, so display-ready
// colour is turned back to linear first. The HUD is premultiplied, so its alpha is kept and undone
// around that. (Same as Lantern's XrCopyPS, on XiWorld's post constant buffer, b0.)
cbuffer PostConstants : register(b0)
{
    float4 params;      // x = 1 to turn display colour into linear, y = 1 to keep alpha (HUD)
    float4 unused;
};

Texture2D srcTex : register(t0);
SamplerState linearClamp : register(s0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float4 main(VSOut input) : SV_TARGET
{
    float4 c = srcTex.SampleLevel(linearClamp, input.uv, 0);
    float a = params.y > 0.5f ? c.a : 1.0f;
    if (params.x > 0.5f)
    {
        float3 straight = c.rgb / max(a, 0.0001f);
        c.rgb = pow(saturate(straight), 2.2f) * a;
    }
    return float4(c.rgb, a);
}
