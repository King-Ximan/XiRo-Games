// Rain streaks made entirely on the GPU from the instance number: a box of drops
// that wraps around the camera. Foresight slows them until they hang like beads.
#include "Common.hlsli"

struct PSIn
{
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float4 color : TEXCOORD1;
    float  kind  : TEXCOORD2;
    float3 wp    : TEXCOORD3;
};

static const float2 Corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };

PSIn main(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    float fi = (float)iid;
    float3 seed = float3(Hash11(fi * 0.731f), Hash11(fi * 1.917f + 3.0f), Hash11(fi * 2.371f + 7.0f));
    float box = rainParams.x;
    float height = rainParams.y;
    float speed = rainParams.z * (0.85f + 0.3f * Hash11(fi * 4.13f));
    float3 wind = float3(2.2f, 0.0f, 1.1f);
    float t = camPos.w;

    float3 p;
    float wx = seed.x * box + wind.x * t;
    float wz = seed.z * box + wind.z * t;
    float wy = seed.y * height - speed * t;
    p.x = camPos.x + (frac((wx - camPos.x) / box + 0.5f) - 0.5f) * box;
    p.z = camPos.z + (frac((wz - camPos.z) / box + 0.5f) - 0.5f) * box;
    p.y = camPos.y + (frac((wy - camPos.y) / height + 0.5f) - 0.5f) * height;

    float3 vel = float3(wind.x, -speed, wind.z);
    float3 axis = normalize(vel);
    float3 toCam = normalize(camPos.xyz - p);
    float3 side = normalize(cross(axis, toCam));
    float2 c = Corners[vid % 6];
    float len = 0.05f + 0.45f * rainParams.w;
    float width = 0.012f + 0.01f * (1.0f - rainParams.w);
    float3 q = p + axis * c.y * len + side * c.x * width;

    PSIn o;
    o.pos = mul(float4(q, 1.0f), viewProj);
    o.uv = c;
    float dist = length(p - camPos.xyz);
    float fade = saturate(1.0f - dist / (box * 0.5f)) * saturate(dist * 0.6f);
    float below = step(-1.9f, p.y);
    o.color = float4(0.55f, 0.65f, 0.8f, 0.22f * fade * below);
    o.kind = 1.0f;
    o.wp = q;
    return o;
}
