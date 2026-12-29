// XiRo: Sentinel - Xi's Tripo models.
//
// GLB files dropped into Sentinel/Models are converted at build time by tools/convert_model.py into
// Assets/Models/<name>.xmdl (one mesh, one base-colour texture). Each is optional: until a model is
// there, the game draws its own placeholder from boxes, spheres and cylinders.
//
// .xmdl (little endian):
//   char[4] 'XMDL', u32 version (1), u32 vertexCount, u32 indexCount,
//   float3 boundsMin, float3 boundsMax, u32 texWidth, u32 texHeight,
//   vertexCount x (float3 pos, float3 normal, float2 uv), indexCount x u32, texWidth*texHeight x RGBA8
// Model space: metres as authored, standing on y = 0, centred on x and z, facing +Z.
#include "pch.h"
#include "Game.h"

using namespace DirectX;
using namespace winrt;

namespace
{
    const wchar_t* ModelFiles[] = {
        L"Assets\\Models\\armblaster.xmdl", L"Assets\\Models\\energyrifle.xmdl", L"Assets\\Models\\sword.xmdl",
        L"Assets\\Models\\ninjastar.xmdl", L"Assets\\Models\\drone.xmdl", L"Assets\\Models\\sentry.xmdl",
        L"Assets\\Models\\crusher.xmdl", L"Assets\\Models\\warden.xmdl", L"Assets\\Models\\relay.xmdl",
    };
    static_assert(sizeof(ModelFiles) / sizeof(ModelFiles[0]) == static_cast<size_t>(Sentinel::ModelKind::Count), "one file per model");

    bool ReadFileBytes(const wchar_t* relativePath, std::vector<uint8_t>& out)
    {
        try
        {
            std::wstring path(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path().c_str());
            path += L"\\";
            path += relativePath;
            FILE* f = nullptr;
            if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (size <= 0) { fclose(f); return false; }
            out.resize(static_cast<size_t>(size));
            size_t got = fread(out.data(), 1, out.size(), f);
            fclose(f);
            return got == out.size();
        }
        catch (...)
        {
            return false;
        }
    }

    template <typename T> bool Take(std::vector<uint8_t> const& d, size_t& pos, T& out)
    {
        if (pos + sizeof(T) > d.size()) return false;
        memcpy(&out, d.data() + pos, sizeof(T));
        pos += sizeof(T);
        return true;
    }

    bool IsWeapon(Sentinel::ModelKind k)
    {
        return k == Sentinel::ModelKind::ArmBlaster || k == Sentinel::ModelKind::EnergyRifle ||
               k == Sentinel::ModelKind::Sword || k == Sentinel::ModelKind::NinjaStar;
    }
}

namespace Sentinel
{
    void Game::LoadModels()
    {
        m_modelCount = 0;
        for (int i = 0; i < static_cast<int>(ModelKind::Count); ++i)
        {
            Model& m = m_models[i];
            m = Model{};
            std::vector<uint8_t> file;
            if (!ReadFileBytes(ModelFiles[i], file)) continue;
            size_t pos = 0;
            char magic[4]{};
            uint32_t version = 0, vertexCount = 0, indexCount = 0, texW = 0, texH = 0;
            XMFLOAT3 lo{}, hi{};
            if (!Take(file, pos, magic) || memcmp(magic, "XMDL", 4) != 0) continue;
            if (!Take(file, pos, version) || version != 1) continue;
            if (!Take(file, pos, vertexCount) || !Take(file, pos, indexCount) || !Take(file, pos, lo) || !Take(file, pos, hi) ||
                !Take(file, pos, texW) || !Take(file, pos, texH)) continue;
            size_t vbBytes = static_cast<size_t>(vertexCount) * 32, ibBytes = static_cast<size_t>(indexCount) * 4;
            size_t texBytes = static_cast<size_t>(texW) * texH * 4;
            if (vertexCount == 0 || indexCount == 0 || pos + vbBytes + ibBytes + texBytes > file.size()) continue;

            D3D11_BUFFER_DESC vb{};
            vb.ByteWidth = static_cast<UINT>(vbBytes);
            vb.Usage = D3D11_USAGE_IMMUTABLE;
            vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA vbData{ file.data() + pos, 0, 0 };
            if (FAILED(m_device->CreateBuffer(&vb, &vbData, m.vb.put()))) continue;
            pos += vbBytes;
            D3D11_BUFFER_DESC ib{};
            ib.ByteWidth = static_cast<UINT>(ibBytes);
            ib.Usage = D3D11_USAGE_IMMUTABLE;
            ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
            D3D11_SUBRESOURCE_DATA ibData{ file.data() + pos, 0, 0 };
            if (FAILED(m_device->CreateBuffer(&ib, &ibData, m.ib.put()))) { m = Model{}; continue; }
            pos += ibBytes;

            if (texW > 0 && texH > 0)
            {
                D3D11_TEXTURE2D_DESC td{};
                td.Width = texW;
                td.Height = texH;
                td.MipLevels = 0;
                td.ArraySize = 1;
                td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                td.SampleDesc.Count = 1;
                td.Usage = D3D11_USAGE_DEFAULT;
                td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
                td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
                com_ptr<ID3D11Texture2D> tex;
                if (SUCCEEDED(m_device->CreateTexture2D(&td, nullptr, tex.put())))
                {
                    m_context->UpdateSubresource(tex.get(), 0, nullptr, file.data() + pos, texW * 4, 0);
                    if (SUCCEEDED(m_device->CreateShaderResourceView(tex.get(), nullptr, m.tex.put())))
                        m_context->GenerateMips(m.tex.get());
                }
            }
            m.count = indexCount;
            m.lo = lo;
            m.hi = hi;
            m.loaded = true;
            ++m_modelCount;
            XiCrash::EventW(L"Model loaded: %s (%u triangles).", ModelFiles[i], indexCount / 3);
        }
    }

    void Game::DrawModel(ModelKind kind, FXMMATRIX world, float size, float emissive, XMFLOAT3 tint)
    {
        Model const& m = m_models[static_cast<int>(kind)];
        if (!m.loaded) return;
        float ex = m.hi.x - m.lo.x, ey = m.hi.y - m.lo.y, ez = m.hi.z - m.lo.z;
        XMMATRIX local;
        if (IsWeapon(kind))
        {
            // Weapons: the longest side is 'size', centred on the grip.
            float longest = std::max(ex, std::max(ey, ez));
            float s = longest > 1e-5f ? size / longest : 1.0f;
            local = XMMatrixTranslation(-(m.lo.x + m.hi.x) * 0.5f, -(m.lo.y + m.hi.y) * 0.5f, -(m.lo.z + m.hi.z) * 0.5f) * XMMatrixScaling(s, s, s);
        }
        else
        {
            // Machines: 'size' tall, standing where they are placed.
            float s = ey > 1e-5f ? size / ey : 1.0f;
            local = XMMatrixTranslation(0.0f, -m.lo.y, 0.0f) * XMMatrixScaling(s, s, s);
        }
        ID3D11ShaderResourceView* tex = m.tex ? m.tex.get() : m_whiteTex.get();
        DrawRaw(m.vb.get(), m.ib.get(), DXGI_FORMAT_R32_UINT, 0, m.count, local * world, tint, emissive, SurfSolid,
                0.6f, 40.0f, 1.0f, XMFLOAT4(0, 0, 0, 0), tex);
    }
}
