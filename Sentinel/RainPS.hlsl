// Rain streak: thin, brighter at the centre line. Drawn additively.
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
    float a = (1.0f - abs(input.uv.x)) * (1.0f - smoothstep(0.5f, 1.0f, abs(input.uv.y)));
    return float4(input.color.rgb * a * input.color.a, 1.0f);
}
