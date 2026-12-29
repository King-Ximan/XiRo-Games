// XiRo: Lantern Over Victoria - C++ mirrors of the shader constant buffers (Common.hlsli).
#pragma once

namespace Lantern
{
    struct FrameConstants
    {
        DirectX::XMFLOAT4X4 viewProj;
        DirectX::XMFLOAT4X4 shadowViewProj;
        DirectX::XMFLOAT4X4 reflViewProj;
        DirectX::XMFLOAT4 camPos;
        DirectX::XMFLOAT4 sunDir;
        DirectX::XMFLOAT4 sunColor;
        DirectX::XMFLOAT4 fogColor;
        DirectX::XMFLOAT4 frameParams;
        DirectX::XMFLOAT4 effects;
        DirectX::XMFLOAT4 lightPos[8];
        DirectX::XMFLOAT4 lightColor[8];
        DirectX::XMFLOAT4 camRight;
        DirectX::XMFLOAT4 camUp;
        DirectX::XMFLOAT4 rainParams;
    };
    static_assert(sizeof(FrameConstants) % 16 == 0, "constant buffer must be 16-byte aligned");

    struct ObjectConstants
    {
        DirectX::XMFLOAT4X4 world;
        DirectX::XMFLOAT4 tint;
        DirectX::XMFLOAT4 material;
        DirectX::XMFLOAT4 extra;
    };
    static_assert(sizeof(ObjectConstants) % 16 == 0, "constant buffer must be 16-byte aligned");

    struct BendConstants
    {
        DirectX::XMFLOAT4X4 bendWorld;
        DirectX::XMFLOAT4 bend;
    };
    static_assert(sizeof(BendConstants) % 16 == 0, "constant buffer must be 16-byte aligned");

    struct PostConstants
    {
        DirectX::XMFLOAT4 a, b, c, d, e, f;
    };
}
