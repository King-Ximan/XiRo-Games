// Particles: one instance per particle, six vertices per quad from SV_VertexID.
// kind: 0 glow   1 streak along velocity   2 flat decal on the ground   3 larva   4 lantern
#include "Common.hlsli"

struct VSIn
{
    float3 pos   : PPOS;
    float  size  : PSZ;
    float3 vel   : PVEL;
    float  kind  : PKIND;
    float4 color : PCOLOR;
    uint   vid   : SV_VertexID;
};

struct PSIn
{
    float4 pos   : SV_POSITION;
    float2 uv    : TEXCOORD0;
    float4 color : TEXCOORD1;
    float  kind  : TEXCOORD2;
    float3 wp    : TEXCOORD3;
};

static const float2 Corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };

PSIn main(VSIn input)
{
    float2 c = Corners[input.vid % 6];
    float3 right = camRight.xyz;
    float3 up = camUp.xyz;
    float3 p = input.pos;
    float s = input.size;

    if (input.kind > 0.5f && input.kind < 1.5f)
    {
        // Streak: stretched along the velocity, facing the camera.
        float speed = length(input.vel);
        float3 axis = speed > 0.001f ? input.vel / speed : float3(0, 1, 0);
        float3 toCam = normalize(camPos.xyz - p);
        float3 side = normalize(cross(axis, toCam));
        float len = s * (1.0f + speed * 0.06f);
        p += axis * c.y * len + side * c.x * s * 0.25f;
    }
    else if (input.kind > 1.5f && input.kind < 2.5f)
    {
        // Decal lying on the ground, turned by its seed.
        float a = input.vel.x;
        float2 r = float2(cos(a) * c.x - sin(a) * c.y, sin(a) * c.x + cos(a) * c.y);
        p += float3(r.x, 0.0f, r.y) * s;
    }
    else if (input.kind > 2.5f && input.kind < 3.5f)
    {
        // Larva: a wriggling sliver along its crawl direction, flat on the deck.
        float3 dir = length(input.vel) > 0.001f ? normalize(input.vel) : float3(1, 0, 0);
        float3 side = float3(-dir.z, 0, dir.x);
        float wig = sin(camPos.w * 18.0f + input.color.a * 40.0f + c.y * 3.0f) * 0.25f;
        p += dir * c.y * s + side * (c.x * s * 0.3f + wig * s) + float3(0, 0.05f, 0);
    }
    else
    {
        p += right * c.x * s + up * c.y * s;
    }

    PSIn o;
    o.pos = mul(float4(p, 1.0f), viewProj);
    o.uv = c;
    o.color = input.color;
    o.kind = input.kind;
    o.wp = p;
    return o;
}
