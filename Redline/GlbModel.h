// XiRo: Redline - loads Tripo 3D models (binary glTF, .glb) at run time.
//
// Reads meshes (positions, normals, texture coordinates, vertex colours, 8/16/32-bit indices),
// the node tree (translation, rotation, scale or a matrix), and PBR materials (base colour factor
// and texture, metallic and roughness factors, emissive). Embedded PNG or JPEG textures are
// decoded with Windows Imaging Component and kept at 2048 pixels or less. Draco-compressed meshes
// are refused with a message (Tripo can export without compression).
#pragma once

#include "Mesh.h"

namespace Redline
{
    struct GlbTexture
    {
        uint32_t width = 0, height = 0;
        std::vector<uint8_t> rgba;
    };

    struct GlbPrimitive
    {
        MeshBuilder mesh;
        int texture = -1;
        XMFLOAT4 baseColor{ 1, 1, 1, 1 };
        float metallic = 0.0f;
        float roughness = 0.6f;
        XMFLOAT3 emissive{ 0, 0, 0 };
        bool blend = false;
    };

    struct GlbModel
    {
        std::vector<GlbPrimitive> prims;
        std::vector<GlbTexture> textures;
        XMFLOAT3 bmin{}, bmax{};
        size_t triangles = 0;
        std::wstring error;
        bool Ok() const { return !prims.empty(); }
    };

    bool LoadGlb(std::vector<uint8_t> const& file, GlbModel& out);

    // Moves and scales a loaded model: turned 'yawDegrees' around Y, sized so its longest
    // horizontal side is 'length' metres (or its height is 'height' metres when length is 0),
    // centred on X and Z, standing on Y = 0 plus 'lift'.
    void FitGlb(GlbModel& model, float yawDegrees, float length, float height, float lift);
}
