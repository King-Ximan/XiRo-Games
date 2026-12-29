// XiRo: Redline - binary glTF loader for Tripo models (see GlbModel.h).
#include "pch.h"
#include "GlbModel.h"

using namespace DirectX;
using namespace winrt;
using namespace winrt::Windows::Data::Json;

namespace
{
    JsonArray Arr(JsonObject const& o, const wchar_t* key)
    {
        if (o && o.HasKey(key) && o.GetNamedValue(key).ValueType() == JsonValueType::Array) return o.GetNamedArray(key);
        return JsonArray();
    }

    JsonObject Obj(JsonObject const& o, const wchar_t* key)
    {
        if (o && o.HasKey(key) && o.GetNamedValue(key).ValueType() == JsonValueType::Object) return o.GetNamedObject(key);
        return nullptr;
    }

    double Num(JsonObject const& o, const wchar_t* key, double fallback)
    {
        if (o && o.HasKey(key) && o.GetNamedValue(key).ValueType() == JsonValueType::Number) return o.GetNamedNumber(key);
        return fallback;
    }

    std::wstring Str(JsonObject const& o, const wchar_t* key)
    {
        if (o && o.HasKey(key) && o.GetNamedValue(key).ValueType() == JsonValueType::String) return std::wstring(o.GetNamedString(key).c_str());
        return std::wstring();
    }

    struct Bin
    {
        const uint8_t* data = nullptr;
        size_t size = 0;
    };

    // Reads an accessor as floats (normalised integers become 0..1), 'comps' values per element.
    bool ReadAccessor(JsonObject const& root, Bin const& bin, int index, std::vector<float>& out, int& comps)
    {
        JsonArray accessors = Arr(root, L"accessors");
        JsonArray views = Arr(root, L"bufferViews");
        if (index < 0 || static_cast<uint32_t>(index) >= accessors.Size()) return false;
        JsonObject acc = accessors.GetObjectAt(static_cast<uint32_t>(index));
        std::wstring type = Str(acc, L"type");
        comps = type == L"SCALAR" ? 1 : type == L"VEC2" ? 2 : type == L"VEC3" ? 3 : type == L"VEC4" ? 4 : type == L"MAT4" ? 16 : 0;
        if (comps == 0) return false;
        size_t count = static_cast<size_t>(Num(acc, L"count", 0));
        int ct = static_cast<int>(Num(acc, L"componentType", 5126));
        bool normalized = acc.HasKey(L"normalized") && acc.GetNamedBoolean(L"normalized");
        out.assign(count * comps, 0.0f);
        if (!acc.HasKey(L"bufferView")) return true;   // all zeros (sparse accessors aren't used by Tripo)
        int vi = static_cast<int>(Num(acc, L"bufferView", -1));
        if (vi < 0 || static_cast<uint32_t>(vi) >= views.Size()) return false;
        JsonObject view = views.GetObjectAt(static_cast<uint32_t>(vi));
        if (static_cast<int>(Num(view, L"buffer", 0)) != 0) return false;
        size_t viewOffset = static_cast<size_t>(Num(view, L"byteOffset", 0));
        size_t viewLength = static_cast<size_t>(Num(view, L"byteLength", 0));
        size_t accOffset = static_cast<size_t>(Num(acc, L"byteOffset", 0));
        size_t compSize = (ct == 5120 || ct == 5121) ? 1 : (ct == 5122 || ct == 5123) ? 2 : 4;
        size_t elemSize = compSize * comps;
        size_t stride = static_cast<size_t>(Num(view, L"byteStride", 0));
        if (stride == 0) stride = elemSize;
        if (count == 0) return true;
        size_t last = viewOffset + accOffset + stride * (count - 1) + elemSize;
        if (last > bin.size || accOffset + stride * (count - 1) + elemSize > viewLength) return false;
        for (size_t i = 0; i < count; ++i)
        {
            const uint8_t* e = bin.data + viewOffset + accOffset + stride * i;
            for (int c = 0; c < comps; ++c)
            {
                const uint8_t* p = e + compSize * c;
                float v = 0.0f;
                switch (ct)
                {
                case 5120: { int8_t x; memcpy(&x, p, 1); v = normalized ? std::max(x / 127.0f, -1.0f) : x; break; }
                case 5121: { uint8_t x = *p; v = normalized ? x / 255.0f : x; break; }
                case 5122: { int16_t x; memcpy(&x, p, 2); v = normalized ? std::max(x / 32767.0f, -1.0f) : x; break; }
                case 5123: { uint16_t x; memcpy(&x, p, 2); v = normalized ? x / 65535.0f : x; break; }
                case 5125: { uint32_t x; memcpy(&x, p, 4); v = static_cast<float>(x); break; }
                default: { memcpy(&v, p, 4); break; }
                }
                out[i * comps + c] = v;
            }
        }
        return true;
    }

    bool ReadIndices(JsonObject const& root, Bin const& bin, int index, std::vector<uint32_t>& out)
    {
        // Read as integers directly so large meshes keep exact indices.
        JsonArray accessors = Arr(root, L"accessors");
        JsonArray views = Arr(root, L"bufferViews");
        if (index < 0 || static_cast<uint32_t>(index) >= accessors.Size()) return false;
        JsonObject acc = accessors.GetObjectAt(static_cast<uint32_t>(index));
        size_t count = static_cast<size_t>(Num(acc, L"count", 0));
        int ct = static_cast<int>(Num(acc, L"componentType", 5125));
        int vi = static_cast<int>(Num(acc, L"bufferView", -1));
        if (vi < 0 || static_cast<uint32_t>(vi) >= views.Size()) return false;
        JsonObject view = views.GetObjectAt(static_cast<uint32_t>(vi));
        size_t offset = static_cast<size_t>(Num(view, L"byteOffset", 0)) + static_cast<size_t>(Num(acc, L"byteOffset", 0));
        size_t size = ct == 5121 ? 1 : ct == 5123 ? 2 : 4;
        size_t stride = static_cast<size_t>(Num(view, L"byteStride", 0));
        if (stride == 0) stride = size;
        if (count == 0 || offset + stride * (count - 1) + size > bin.size) return false;
        out.resize(count);
        for (size_t i = 0; i < count; ++i)
        {
            const uint8_t* p = bin.data + offset + stride * i;
            if (size == 1) out[i] = *p;
            else if (size == 2) { uint16_t x; memcpy(&x, p, 2); out[i] = x; }
            else { uint32_t x; memcpy(&x, p, 4); out[i] = x; }
        }
        return true;
    }

    bool DecodeImage(const uint8_t* data, size_t size, Redline::GlbTexture& tex)
    {
        com_ptr<IWICImagingFactory> factory;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put())))) return false;
        com_ptr<IWICStream> stream;
        if (FAILED(factory->CreateStream(stream.put()))) return false;
        if (FAILED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(size)))) return false;
        com_ptr<IWICBitmapDecoder> decoder;
        if (FAILED(factory->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnDemand, decoder.put()))) return false;
        com_ptr<IWICBitmapFrameDecode> frame;
        if (FAILED(decoder->GetFrame(0, frame.put()))) return false;
        UINT w = 0, h = 0;
        frame->GetSize(&w, &h);
        if (w == 0 || h == 0) return false;
        com_ptr<IWICBitmapSource> source = frame;
        // Keep textures at 2048 or less (memory on the Series S).
        if (w > 2048 || h > 2048)
        {
            float k = 2048.0f / static_cast<float>(std::max(w, h));
            UINT nw = std::max<UINT>(1, static_cast<UINT>(w * k)), nh = std::max<UINT>(1, static_cast<UINT>(h * k));
            com_ptr<IWICBitmapScaler> scaler;
            if (SUCCEEDED(factory->CreateBitmapScaler(scaler.put())) &&
                SUCCEEDED(scaler->Initialize(source.get(), nw, nh, WICBitmapInterpolationModeFant)))
            {
                source = scaler;
                w = nw;
                h = nh;
            }
        }
        com_ptr<IWICFormatConverter> conv;
        if (FAILED(factory->CreateFormatConverter(conv.put()))) return false;
        if (FAILED(conv->Initialize(source.get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return false;
        tex.width = w;
        tex.height = h;
        tex.rgba.resize(static_cast<size_t>(w) * h * 4);
        return SUCCEEDED(conv->CopyPixels(nullptr, w * 4, static_cast<UINT>(tex.rgba.size()), tex.rgba.data()));
    }

    XMMATRIX NodeMatrix(JsonObject const& node)
    {
        JsonArray m = Arr(node, L"matrix");
        if (m.Size() == 16)
        {
            XMFLOAT4X4 f;
            float* p = &f._11;
            for (uint32_t i = 0; i < 16; ++i) p[i] = static_cast<float>(m.GetNumberAt(i));
            return XMLoadFloat4x4(&f);   // glTF is column-major, which is DirectXMath's row-vector layout
        }
        XMVECTOR t = XMVectorZero(), r = XMQuaternionIdentity(), s = XMVectorSplatOne();
        JsonArray ta = Arr(node, L"translation"), ra = Arr(node, L"rotation"), sa = Arr(node, L"scale");
        if (ta.Size() == 3) t = XMVectorSet(static_cast<float>(ta.GetNumberAt(0)), static_cast<float>(ta.GetNumberAt(1)), static_cast<float>(ta.GetNumberAt(2)), 0);
        if (ra.Size() == 4) r = XMVectorSet(static_cast<float>(ra.GetNumberAt(0)), static_cast<float>(ra.GetNumberAt(1)), static_cast<float>(ra.GetNumberAt(2)), static_cast<float>(ra.GetNumberAt(3)));
        if (sa.Size() == 3) s = XMVectorSet(static_cast<float>(sa.GetNumberAt(0)), static_cast<float>(sa.GetNumberAt(1)), static_cast<float>(sa.GetNumberAt(2)), 0);
        return XMMatrixScalingFromVector(s) * XMMatrixRotationQuaternion(XMQuaternionNormalize(r)) * XMMatrixTranslationFromVector(t);
    }
}

namespace Redline
{
    bool LoadGlb(std::vector<uint8_t> const& file, GlbModel& out)
    {
        out = GlbModel{};
        try
        {
            if (file.size() < 20) { out.error = L"the file is too small"; return false; }
            uint32_t magic, version, length;
            memcpy(&magic, file.data(), 4);
            memcpy(&version, file.data() + 4, 4);
            memcpy(&length, file.data() + 8, 4);
            if (magic != 0x46546C67u) { out.error = L"not a .glb file"; return false; }
            if (version != 2) { out.error = L"glTF version is not 2"; return false; }
            size_t pos = 12;
            std::string json;
            Bin bin;
            while (pos + 8 <= file.size())
            {
                uint32_t chunkLen, chunkType;
                memcpy(&chunkLen, file.data() + pos, 4);
                memcpy(&chunkType, file.data() + pos + 4, 4);
                pos += 8;
                if (pos + chunkLen > file.size()) break;
                if (chunkType == 0x4E4F534Au) json.assign(reinterpret_cast<const char*>(file.data() + pos), chunkLen);
                else if (chunkType == 0x004E4942u) { bin.data = file.data() + pos; bin.size = chunkLen; }
                pos += (chunkLen + 3) & ~3u;
            }
            if (json.empty()) { out.error = L"no glTF data in the file"; return false; }
            JsonObject root = JsonObject::Parse(winrt::to_hstring(json));
            JsonArray required = Arr(root, L"extensionsRequired");
            for (uint32_t i = 0; i < required.Size(); ++i)
            {
                std::wstring ext(required.GetStringAt(i).c_str());
                if (ext == L"KHR_draco_mesh_compression" || ext == L"EXT_meshopt_compression")
                {
                    out.error = L"the mesh is compressed (" + ext + L"); export it from Tripo without compression";
                    return false;
                }
            }

            JsonArray materials = Arr(root, L"materials");
            JsonArray textures = Arr(root, L"textures");
            JsonArray images = Arr(root, L"images");
            JsonArray views = Arr(root, L"bufferViews");
            JsonArray meshes = Arr(root, L"meshes");
            JsonArray nodes = Arr(root, L"nodes");

            // Textures: decode each image used by a material once.
            std::map<int, int> imageToTexture;
            auto textureFor = [&](int texIndex) -> int
            {
                if (texIndex < 0 || static_cast<uint32_t>(texIndex) >= textures.Size()) return -1;
                JsonObject t = textures.GetObjectAt(static_cast<uint32_t>(texIndex));
                int img = static_cast<int>(Num(t, L"source", -1));
                if (img < 0 || static_cast<uint32_t>(img) >= images.Size()) return -1;
                auto found = imageToTexture.find(img);
                if (found != imageToTexture.end()) return found->second;
                JsonObject im = images.GetObjectAt(static_cast<uint32_t>(img));
                int vi = static_cast<int>(Num(im, L"bufferView", -1));
                int result = -1;
                if (vi >= 0 && static_cast<uint32_t>(vi) < views.Size() && bin.data)
                {
                    JsonObject v = views.GetObjectAt(static_cast<uint32_t>(vi));
                    size_t off = static_cast<size_t>(Num(v, L"byteOffset", 0)), len = static_cast<size_t>(Num(v, L"byteLength", 0));
                    GlbTexture tex;
                    if (off + len <= bin.size && DecodeImage(bin.data + off, len, tex))
                    {
                        out.textures.push_back(std::move(tex));
                        result = static_cast<int>(out.textures.size() - 1);
                    }
                }
                imageToTexture[img] = result;
                return result;
            };

            // One primitive group per material.
            std::map<int, size_t> groups;
            auto group = [&](int mat) -> GlbPrimitive&
            {
                auto it = groups.find(mat);
                if (it != groups.end()) return out.prims[it->second];
                GlbPrimitive p;
                if (mat >= 0 && static_cast<uint32_t>(mat) < materials.Size())
                {
                    JsonObject m = materials.GetObjectAt(static_cast<uint32_t>(mat));
                    JsonObject pbr = Obj(m, L"pbrMetallicRoughness");
                    JsonArray bc = Arr(pbr, L"baseColorFactor");
                    if (bc.Size() == 4) p.baseColor = XMFLOAT4(static_cast<float>(bc.GetNumberAt(0)), static_cast<float>(bc.GetNumberAt(1)), static_cast<float>(bc.GetNumberAt(2)), static_cast<float>(bc.GetNumberAt(3)));
                    p.metallic = static_cast<float>(Num(pbr, L"metallicFactor", 1.0));
                    p.roughness = static_cast<float>(Num(pbr, L"roughnessFactor", 1.0));
                    JsonObject bt = Obj(pbr, L"baseColorTexture");
                    if (bt) p.texture = textureFor(static_cast<int>(Num(bt, L"index", -1)));
                    JsonArray em = Arr(m, L"emissiveFactor");
                    if (em.Size() == 3) p.emissive = XMFLOAT3(static_cast<float>(em.GetNumberAt(0)), static_cast<float>(em.GetNumberAt(1)), static_cast<float>(em.GetNumberAt(2)));
                    p.blend = Str(m, L"alphaMode") == L"BLEND";
                    // Tripo often exports metallic 1 with a metallic texture we don't read: keep it believable.
                    if (p.metallic > 0.9f && !Obj(pbr, L"metallicRoughnessTexture")) p.metallic = 0.6f;
                    p.roughness = std::clamp(p.roughness, 0.08f, 1.0f);
                }
                out.prims.push_back(std::move(p));
                groups[mat] = out.prims.size() - 1;
                return out.prims.back();
            };

            auto addMesh = [&](int meshIndex, FXMMATRIX world)
            {
                if (meshIndex < 0 || static_cast<uint32_t>(meshIndex) >= meshes.Size()) return;
                JsonArray prims = Arr(meshes.GetObjectAt(static_cast<uint32_t>(meshIndex)), L"primitives");
                for (uint32_t k = 0; k < prims.Size(); ++k)
                {
                    JsonObject prim = prims.GetObjectAt(k);
                    if (static_cast<int>(Num(prim, L"mode", 4)) != 4) continue;
                    JsonObject attrs = Obj(prim, L"attributes");
                    if (!attrs || !attrs.HasKey(L"POSITION")) continue;
                    std::vector<float> P, Nn, T, C;
                    int pc = 0, nc = 0, tc = 0, cc = 0;
                    if (!ReadAccessor(root, bin, static_cast<int>(Num(attrs, L"POSITION", -1)), P, pc) || pc != 3) continue;
                    bool hasN = attrs.HasKey(L"NORMAL") && ReadAccessor(root, bin, static_cast<int>(Num(attrs, L"NORMAL", -1)), Nn, nc) && nc == 3;
                    bool hasT = attrs.HasKey(L"TEXCOORD_0") && ReadAccessor(root, bin, static_cast<int>(Num(attrs, L"TEXCOORD_0", -1)), T, tc) && tc == 2;
                    bool hasC = attrs.HasKey(L"COLOR_0") && ReadAccessor(root, bin, static_cast<int>(Num(attrs, L"COLOR_0", -1)), C, cc) && (cc == 3 || cc == 4);
                    size_t vcount = P.size() / 3;
                    std::vector<uint32_t> idx;
                    if (prim.HasKey(L"indices")) { if (!ReadIndices(root, bin, static_cast<int>(Num(prim, L"indices", -1)), idx)) continue; }
                    else { idx.resize(vcount); for (size_t i = 0; i < vcount; ++i) idx[i] = static_cast<uint32_t>(i); }

                    GlbPrimitive& g = group(static_cast<int>(Num(prim, L"material", -1)));
                    MeshBuilder part;
                    part.verts.reserve(vcount);
                    for (size_t i = 0; i < vcount; ++i)
                    {
                        Vertex v{};
                        v.pos = XMFLOAT3(P[i * 3], P[i * 3 + 1], P[i * 3 + 2]);
                        v.normal = hasN ? XMFLOAT3(Nn[i * 3], Nn[i * 3 + 1], Nn[i * 3 + 2]) : XMFLOAT3(0, 1, 0);
                        v.uv = hasT ? XMFLOAT2(T[i * 2], T[i * 2 + 1]) : XMFLOAT2(0, 0);
                        v.color = hasC ? XMFLOAT4(C[i * cc], C[i * cc + 1], C[i * cc + 2], cc == 4 ? C[i * cc + 3] : 1.0f) : XMFLOAT4(1, 1, 1, 1);
                        part.verts.push_back(v);
                    }
                    for (size_t i = 0; i + 2 < idx.size(); i += 3)
                        if (idx[i] < vcount && idx[i + 1] < vcount && idx[i + 2] < vcount) part.Tri(idx[i], idx[i + 1], idx[i + 2]);
                    if (!hasN) part.SmoothNormals(0, 0);
                    g.mesh.Append(part, world);
                    out.triangles += part.indices.size() / 3;
                }
            };

            // Walk the scene's node tree.
            std::vector<int> roots;
            JsonArray scenes = Arr(root, L"scenes");
            int sceneIndex = static_cast<int>(Num(root, L"scene", 0));
            if (scenes.Size() > 0 && static_cast<uint32_t>(sceneIndex) < scenes.Size())
            {
                JsonArray rn = Arr(scenes.GetObjectAt(static_cast<uint32_t>(sceneIndex)), L"nodes");
                for (uint32_t i = 0; i < rn.Size(); ++i) roots.push_back(static_cast<int>(rn.GetNumberAt(i)));
            }
            if (roots.empty())
            {
                std::vector<bool> child(nodes.Size(), false);
                for (uint32_t i = 0; i < nodes.Size(); ++i)
                {
                    JsonArray ch = Arr(nodes.GetObjectAt(i), L"children");
                    for (uint32_t k = 0; k < ch.Size(); ++k) { uint32_t c = static_cast<uint32_t>(ch.GetNumberAt(k)); if (c < child.size()) child[c] = true; }
                }
                for (uint32_t i = 0; i < nodes.Size(); ++i) if (!child[i]) roots.push_back(static_cast<int>(i));
            }
            struct Item { int node; XMFLOAT4X4 parent; int depth; };
            std::vector<Item> stack;
            XMFLOAT4X4 identity;
            XMStoreFloat4x4(&identity, XMMatrixIdentity());
            for (int r : roots) stack.push_back({ r, identity, 0 });
            while (!stack.empty())
            {
                Item it = stack.back();
                stack.pop_back();
                if (it.node < 0 || static_cast<uint32_t>(it.node) >= nodes.Size() || it.depth > 64) continue;
                JsonObject node = nodes.GetObjectAt(static_cast<uint32_t>(it.node));
                XMMATRIX world = NodeMatrix(node) * XMLoadFloat4x4(&it.parent);
                if (node.HasKey(L"mesh")) addMesh(static_cast<int>(Num(node, L"mesh", -1)), world);
                XMFLOAT4X4 w;
                XMStoreFloat4x4(&w, world);
                JsonArray ch = Arr(node, L"children");
                for (uint32_t k = 0; k < ch.Size(); ++k) stack.push_back({ static_cast<int>(ch.GetNumberAt(k)), w, it.depth + 1 });
            }
            if (nodes.Size() == 0)
                for (uint32_t m = 0; m < meshes.Size(); ++m) addMesh(static_cast<int>(m), XMMatrixIdentity());

            out.prims.erase(std::remove_if(out.prims.begin(), out.prims.end(), [](GlbPrimitive const& p) { return p.mesh.Empty(); }), out.prims.end());
            if (out.prims.empty()) { out.error = L"no triangle meshes in the file"; return false; }
            out.bmin = XMFLOAT3(FLT_MAX, FLT_MAX, FLT_MAX);
            out.bmax = XMFLOAT3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
            for (auto const& p : out.prims)
            {
                XMFLOAT3 mn, mx;
                p.mesh.Bounds(mn, mx);
                out.bmin = XMFLOAT3(std::min(out.bmin.x, mn.x), std::min(out.bmin.y, mn.y), std::min(out.bmin.z, mn.z));
                out.bmax = XMFLOAT3(std::max(out.bmax.x, mx.x), std::max(out.bmax.y, mx.y), std::max(out.bmax.z, mx.z));
            }
            return true;
        }
        catch (winrt::hresult_error const& e)
        {
            out.prims.clear();
            out.error = L"the glTF data could not be read (" + std::wstring(e.message().c_str()) + L")";
            return false;
        }
        catch (...)
        {
            out.prims.clear();
            out.error = L"the file could not be read";
            return false;
        }
    }

    void FitGlb(GlbModel& model, float yawDegrees, float length, float height, float lift)
    {
        XMMATRIX turn = XMMatrixRotationY(XMConvertToRadians(yawDegrees));
        XMFLOAT3 mn(FLT_MAX, FLT_MAX, FLT_MAX), mx(-FLT_MAX, -FLT_MAX, -FLT_MAX);
        for (auto& p : model.prims)
            for (auto& v : p.mesh.verts)
            {
                XMStoreFloat3(&v.pos, XMVector3TransformCoord(XMLoadFloat3(&v.pos), turn));
                XMStoreFloat3(&v.normal, XMVector3Normalize(XMVector3TransformNormal(XMLoadFloat3(&v.normal), turn)));
                mn = XMFLOAT3(std::min(mn.x, v.pos.x), std::min(mn.y, v.pos.y), std::min(mn.z, v.pos.z));
                mx = XMFLOAT3(std::max(mx.x, v.pos.x), std::max(mx.y, v.pos.y), std::max(mx.z, v.pos.z));
            }
        float sizeXZ = std::max(mx.x - mn.x, mx.z - mn.z);
        float sizeY = mx.y - mn.y;
        float k = 1.0f;
        if (length > 0.0f && sizeXZ > 1e-4f) k = length / sizeXZ;
        else if (height > 0.0f && sizeY > 1e-4f) k = height / sizeY;
        float cx = (mn.x + mx.x) * 0.5f, cz = (mn.z + mx.z) * 0.5f;
        for (auto& p : model.prims)
            for (auto& v : p.mesh.verts)
            {
                v.pos.x = (v.pos.x - cx) * k;
                v.pos.y = (v.pos.y - mn.y) * k + lift;
                v.pos.z = (v.pos.z - cz) * k;
            }
        model.bmin = XMFLOAT3((mn.x - cx) * k, lift, (mn.z - cz) * k);
        model.bmax = XMFLOAT3((mx.x - cx) * k, (mx.y - mn.y) * k + lift, (mx.z - cz) * k);
    }
}
