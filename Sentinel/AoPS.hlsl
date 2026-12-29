// Screen-space ambient occlusion at half resolution, from the depth buffer alone.
// Creases, corners and contact points darken the way a film renderer's bounce light would.
cbuffer PostConstants : register(b2)
{
    float4 target;      // xy = render size in pixels (part of the depth target in use), zw = 1 / that
    float4 proj;        // x = near, y = far, z = tan(half fov x), w = tan(half fov y)
    float4 params;      // x = radius (m), y = intensity, z = time, w = stereo mode (0 mono, 1 SBS, 2 TB)
    float4 unused;
};

Texture2D depthTex : register(t0);

struct VSOut
{
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

float Depth(float2 fullUv)
{
    int2 px = int2(clamp(fullUv, 0.0f, 0.9999f) * target.xy);
    return depthTex.Load(int3(px, 0)).r;
}

float LinearZ(float d)
{
    float n = proj.x, f = proj.y;
    d = saturate((d - 0.02f) / 0.98f);     // the world uses depth 0.02..1 (hands 0..0.02)
    return n * f / (f - d * (f - n));
}

// Per-eye uv to full-image uv and back.
float2 ToFull(float2 eyeUv, float eye)
{
    if (params.w > 0.5f && params.w < 1.5f) return float2((eye + eyeUv.x) * 0.5f, eyeUv.y);
    if (params.w > 1.5f) return float2(eyeUv.x, (eye + eyeUv.y) * 0.5f);
    return eyeUv;
}

float3 ViewPos(float2 eyeUv, float z)
{
    return float3((eyeUv.x * 2.0f - 1.0f) * proj.z * z, (1.0f - eyeUv.y * 2.0f) * proj.w * z, z);
}

float4 main(VSOut input) : SV_TARGET
{
    float2 uv = input.uv;
    float eye = 0.0f;
    float2 eyeUv = uv;
    if (params.w > 0.5f && params.w < 1.5f) { eye = floor(uv.x * 2.0f); eyeUv.x = frac(uv.x * 2.0f); }
    if (params.w > 1.5f) { eye = floor(uv.y * 2.0f); eyeUv.y = frac(uv.y * 2.0f); }

    float d = Depth(uv);
    if (d < 0.02f || d > 0.99999f) return float4(1, 1, 1, 1);   // XiRo's hands and the sky
    float z = LinearZ(d);
    if (z > 300.0f) return float4(1, 1, 1, 1);
    float3 p = ViewPos(eyeUv, z);
    float3 n = normalize(cross(ddy(p), ddx(p)));
    if (dot(n, p) > 0.0f) n = -n;   // face the camera

    float radius = params.x;
    float2 rUv = float2(radius / (2.0f * proj.z * z), radius / (2.0f * proj.w * z));
    rUv = min(rUv, 0.12f);

    // A rotated spiral of samples; the rotation changes per pixel, and the composite blurs the noise.
    float rot = frac(sin(dot(floor(input.pos.xy), float2(12.9898f, 78.233f))) * 43758.5453f) * 6.2831853f;
    float sum = 0.0f;
    const int count = 12;
    [unroll] for (int i = 0; i < count; ++i)
    {
        float t = (i + 0.5f) / count;
        float a = rot + i * 2.3999632f;      // golden angle
        float2 o = float2(cos(a), sin(a)) * t * rUv;
        float2 suv = saturate(eyeUv + o);
        float sz = LinearZ(Depth(ToFull(suv, eye)));
        float3 sp = ViewPos(suv, sz);
        float3 v = sp - p;
        float vv = dot(v, v);
        float falloff = saturate(1.0f - vv / (4.0f * radius * radius));
        sum += max(0.0f, dot(v, n) - 0.015f * z) / (vv + 0.02f) * falloff;
    }
    float ao = saturate(1.0f - params.y * radius * sum / count);
    ao = ao * ao;
    return float4(ao, ao, ao, 1.0f);
}
