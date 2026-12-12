//---------------------------------------------------------------------------
//! @file   RenderProbe.cpp
//! @brief  Self-contained offscreen D3D11 render self-check (migration verify loop).
//!         Own D3D11 device (independent of DxLib), D3DCompile HLSL, Assimp mesh,
//!         perspective camera + Lambert light + depth, readback, own PNG encoder.
//!         Run with --dx11-render-probe.
//---------------------------------------------------------------------------
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <DirectXMath.h>
#include <cstring>
#include <cmath>
#include <utility>

#include "System/Graphics/Particle.h"
#include "System/Graphics/RendererDX11.h"
#include "System/Graphics/GameRender.h"
#include "System/Graphics/SkinnedMesh.h"
#include "System/Graphics/AnimationController.h"
#include "System/Graphics/SkinnedRenderer.h"
#include "imgui.h"
#include "backends/imgui_impl_dx11.h"

#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

#include "System/Graphics/Particle.h"
#include "System/Graphics/ParticleManager.h"
#include "System/Graphics/TextureLoader.h"

#include <fstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <random>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace {

// ---- status logger (ASCII) ----
static std::ofstream g_status;
static void Log(const char* msg)
{
    if(g_status.is_open()) { g_status << msg << "\n"; g_status.flush(); }
}

// ---- minimal CRC32 (for PNG chunks) ----
static uint32_t CrcTable[256];
static void BuildCrcTable()
{
    for(uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for(int k = 0; k < 8; ++k)
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        CrcTable[i] = c;
    }
}
static uint32_t Crc32(uint32_t crc, const unsigned char* data, size_t len)
{
    uint32_t c = crc ^ 0xFFFFFFFFu;
    for(size_t i = 0; i < len; ++i)
        c = CrcTable[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static uint32_t Adler32(const unsigned char* data, size_t len)
{
    const uint32_t MOD = 65521u;
    uint32_t a = 1, b = 0;
    for(size_t i = 0; i < len; ++i) { a = (a + data[i]) % MOD; b = (b + a) % MOD; }
    return (b << 16) | a;
}
static void Be32(std::vector<unsigned char>& out, uint32_t v)
{
    out.push_back((unsigned char)(v >> 24)); out.push_back((unsigned char)(v >> 16));
    out.push_back((unsigned char)(v >> 8));  out.push_back((unsigned char)(v));
}
static void Le16(std::vector<unsigned char>& out, uint16_t v)
{
    out.push_back((unsigned char)(v)); out.push_back((unsigned char)(v >> 8));
}
static void WriteChunk(std::vector<unsigned char>& png, const char* type,
                       const unsigned char* data, size_t len)
{
    Be32(png, (uint32_t)len);
    size_t typeStart = png.size();
    for(int i = 0; i < 4; ++i) png.push_back((unsigned char)type[i]);
    for(size_t i = 0; i < len; ++i) png.push_back(data[i]);
    uint32_t crc = Crc32(0, &png[typeStart], 4 + len);
    Be32(png, crc);
}

static bool CompileShader(const char* src, const char* entry, const char* target,
                          ComPtr<ID3DBlob>& out, const char* tag)
{
    ComPtr<ID3DBlob> err;
    HRESULT hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr,
                            entry, target, 0, 0, &out, &err);
    if(FAILED(hr)) {
        if(err) Log((const char*)err->GetBufferPointer());
        Log(tag);
        return false;
    }
    return true;
}

// ---- vertex layout ----
struct Vertex {
    float px, py, pz;
    float nx, ny, nz;
    float u, v;
};

struct CBData {
    XMFLOAT4X4 mvp;
    XMFLOAT4X4 model;
    XMFLOAT4   lightDir;
    XMFLOAT4   baseColor;
};

// ---- collect mesh -> absolute node transform (column convention) ----
// FBX meshes attach to scene nodes that carry scale/offset (Player1's mesh coords
// are stored in a huge bind space and only its node transform brings them to
// character size). Raw mesh vertices without this transform render as a giant sheet.
static void CollectMeshXforms(const aiNode* node, const aiMatrix4x4& parent,
                              std::unordered_map<unsigned, aiMatrix4x4>& out)
{
    aiMatrix4x4 abs = parent * node->mTransformation;
    for(unsigned m = 0; m < node->mNumMeshes; ++m)
        out[node->mMeshes[m]] = abs;
    for(unsigned c = 0; c < node->mNumChildren; ++c)
        CollectMeshXforms(node->mChildren[c], abs, out);
}

// ---- load a mesh from an FBX via Assimp ----
static bool LoadMesh(const char* path,
                     std::vector<Vertex>& verts, std::vector<uint32_t>& indices,
                     float outBox[6])
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(path,
        aiProcess_Triangulate | aiProcess_GenNormals | aiProcess_ValidateDataStructure);
    if(scene == nullptr || !scene->HasMeshes()) {
        Log("assimp load failed");
        return false;
    }

    std::unordered_map<unsigned, aiMatrix4x4> xforms;
    if(scene->mRootNode != nullptr)
        CollectMeshXforms(scene->mRootNode, aiMatrix4x4(), xforms);

    float mn[3] = {1e9f, 1e9f, 1e9f};
    float mx[3] = {-1e9f, -1e9f, -1e9f};

    for(unsigned m = 0; m < scene->mNumMeshes; ++m) {
        const aiMesh* mesh = scene->mMeshes[m];
        uint32_t base = (uint32_t)verts.size();

        aiMatrix4x4 T = xforms.count(m) ? xforms[m] : aiMatrix4x4();
        aiMatrix3x3 rot(T.a1, T.a2, T.a3, T.b1, T.b2, T.b3, T.c1, T.c2, T.c3);

        bool hasN = mesh->HasNormals();
        bool hasUV = (mesh->mTextureCoords[0] != nullptr);
        for(unsigned i = 0; i < mesh->mNumVertices; ++i) {
            Vertex v{};
            aiVector3D p = T * mesh->mVertices[i];
            v.px = p.x; v.py = p.y; v.pz = p.z;
            if(hasN) { aiVector3D n = rot * mesh->mNormals[i]; n.Normalize(); v.nx = n.x; v.ny = n.y; v.nz = n.z; }
            else     { v.ny = 1.0f; }
            if(hasUV) { v.u = mesh->mTextureCoords[0][i].x; v.v = mesh->mTextureCoords[0][i].y; }
            verts.push_back(v);

            mn[0] = std::min(mn[0], v.px); mx[0] = std::max(mx[0], v.px);
            mn[1] = std::min(mn[1], v.py); mx[1] = std::max(mx[1], v.py);
            mn[2] = std::min(mn[2], v.pz); mx[2] = std::max(mx[2], v.pz);
        }
        for(unsigned f = 0; f < mesh->mNumFaces; ++f) {
            const aiFace& face = mesh->mFaces[f];
            for(unsigned k = 0; k < face.mNumIndices; ++k)
                indices.push_back(base + face.mIndices[k]);
        }
    }

    outBox[0] = mn[0]; outBox[1] = mn[1]; outBox[2] = mn[2];
    outBox[3] = mx[0]; outBox[4] = mx[1]; outBox[5] = mx[2];
    return !verts.empty();
}

// ---- skinned-mesh support moved to System/Graphics (Stage4 step 3):
// SkinnedMesh (asset + palette), AnimationController (playback), SkinnedRenderer
// (draw). The probe below only keeps diagnostics/metrics. ----

}   // namespace

// ---- encode RGBA image to an (uncompressed) PNG file ----
// Exported for DxCoexistLayer (Stage4 E0); probes call it identically.
// Kept OUTSIDE the anonymous namespace above (needs external linkage) while
// the CRC/zlib helpers it uses stay namespace-internal to this TU.
bool WritePngRGBA(const wchar_t* path, unsigned w, unsigned h,
                  const unsigned char* rgba, unsigned srcStride)
{
    BuildCrcTable();
    std::vector<unsigned char> raw;
    raw.reserve((size_t)h * (1 + (size_t)w * 4));
    for(unsigned y = 0; y < h; ++y) {
        raw.push_back(0);
        const unsigned char* row = rgba + (size_t)y * srcStride;
        for(unsigned x = 0; x < w; ++x) {
            raw.push_back(row[x * 4 + 0]);
            raw.push_back(row[x * 4 + 1]);
            raw.push_back(row[x * 4 + 2]);
            raw.push_back(row[x * 4 + 3]);
        }
    }
    std::vector<unsigned char> zlib;
    zlib.push_back(0x78); zlib.push_back(0x01);
    size_t pos = 0; const size_t MAX_BLOCK = 65535;
    while(pos < raw.size()) {
        size_t n = raw.size() - pos; bool last = true;
        if(n > MAX_BLOCK) { n = MAX_BLOCK; last = false; }
        zlib.push_back(last ? 0x80 : 0x00);
        Le16(zlib, (uint16_t)n); Le16(zlib, (uint16_t)(~(uint16_t)n));
        for(size_t i = 0; i < n; ++i) zlib.push_back(raw[pos + i]);
        pos += n;
    }
    if(raw.empty()) { zlib.push_back(0x80); Le16(zlib, 0); Le16(zlib, 0xFFFF); }
    Be32(zlib, Adler32(raw.data(), raw.size()));

    std::vector<unsigned char> png;
    const unsigned char sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    for(int i = 0; i < 8; ++i) png.push_back(sig[i]);
    std::vector<unsigned char> ihdr;
    Be32(ihdr, w); Be32(ihdr, h);
    ihdr.push_back(8); ihdr.push_back(6); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    WriteChunk(png, "IHDR", ihdr.data(), ihdr.size());
    size_t zi = 0;
    while(zi < zlib.size()) {
        size_t n = zlib.size() - zi; if(n > MAX_BLOCK) n = MAX_BLOCK;
        WriteChunk(png, "IDAT", &zlib[zi], n); zi += n;
    }
    WriteChunk(png, "IEND", nullptr, 0);

    std::ofstream out(path, std::ios::binary);
    if(!out.is_open()) { Log("png open failed"); return false; }
    out.write((const char*)png.data(), (std::streamsize)png.size());
    out.flush();
    return out.good();
}

//! Offscreen D3D11 model self-check.
void RunDx11RenderProbe()
{
    g_status.open("dx11_probe_status.txt");
    Log("render probe begin");

    const unsigned W = 160, H = 120;

    std::vector<Vertex> verts;
    std::vector<uint32_t> indices;
    float box[6];
    const bool meshOk = LoadMesh("data/Game/Models/Object/SmallCrystal.fbx", verts, indices, box);

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 3, D3D11_SDK_VERSION, &device, &fl, &context);
    if(FAILED(hr)) { Log("D3D11CreateDevice failed"); g_status.close(); return; }
    Log("device created");

    if(!meshOk) { Log("no mesh; abort render"); g_status.close(); return; }
    {
        std::string s = "verts=" + std::to_string(verts.size()) + " indices=" + std::to_string(indices.size());
        Log(s.c_str());
    }

    // fit matrix: center + uniform scale to ~2 units
    float cx = (box[0] + box[3]) * 0.5f;
    float cy = (box[1] + box[4]) * 0.5f;
    float cz = (box[2] + box[5]) * 0.5f;
    float sx = box[3] - box[0], sy = box[4] - box[1], sz = box[5] - box[2];
    float ext = sx; if(sy > ext) ext = sy; if(sz > ext) ext = sz;
    float sc = (ext > 1e-5f) ? (2.0f / ext) : 1.0f;

    XMMATRIX model = XMMatrixMultiply(XMMatrixTranslation(-cx, -cy, -cz), XMMatrixScaling(sc, sc, sc));
    XMMATRIX view  = XMMatrixLookAtLH(XMVectorSet(0.0f, 0.0f, -4.0f, 1.0f), XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    XMMATRIX proj  = XMMatrixPerspectiveFovLH(XMConvertToRadians(40.0f), (float)W / (float)H, 0.1f, 100.0f);
    XMMATRIX mvp   = model * view * proj;

    CBData cb{};
    XMStoreFloat4x4(&cb.mvp, XMMatrixTranspose(mvp));   // HLSL cbuffer = transposed (mul(v,M))
    XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
    XMStoreFloat4(&cb.lightDir, XMVector3Normalize(XMVectorSet(0.3f, -1.0f, -0.6f, 0.0f)));
    cb.baseColor = XMFLOAT4(0.85f, 0.72f, 0.50f, 1.0f);

    // render target
    D3D11_TEXTURE2D_DESC rtDesc{};
    rtDesc.Width = W; rtDesc.Height = H; rtDesc.MipLevels = 1; rtDesc.ArraySize = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rtDesc.SampleDesc.Count = 1;
    rtDesc.Usage = D3D11_USAGE_DEFAULT; rtDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt;
    if(FAILED(device->CreateTexture2D(&rtDesc, nullptr, &rt))) { Log("rt failed"); g_status.close(); return; }
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(rt.Get(), nullptr, &rtv);

    // depth
    D3D11_TEXTURE2D_DESC dpDesc = rtDesc;
    dpDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dpDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> depth;
    device->CreateTexture2D(&dpDesc, nullptr, &depth);
    ComPtr<ID3D11DepthStencilView> dsv;
    device->CreateDepthStencilView(depth.Get(), nullptr, &dsv);

    // staging readback
    D3D11_TEXTURE2D_DESC stDesc = rtDesc;
    stDesc.Usage = D3D11_USAGE_STAGING; stDesc.BindFlags = 0; stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st;
    if(FAILED(device->CreateTexture2D(&stDesc, nullptr, &st))) { Log("staging failed"); g_status.close(); return; }

    // vertex + index buffers
    D3D11_SUBRESOURCE_DATA vbInit{ verts.data(), 0, 0 };
    D3D11_BUFFER_DESC vbDesc{}; vbDesc.ByteWidth = (UINT)(verts.size() * sizeof(Vertex));
    vbDesc.Usage = D3D11_USAGE_DEFAULT; vbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ComPtr<ID3D11Buffer> vb;
    if(FAILED(device->CreateBuffer(&vbDesc, &vbInit, &vb))) { Log("vb failed"); g_status.close(); return; }

    D3D11_SUBRESOURCE_DATA ibInit{ indices.data(), 0, 0 };
    D3D11_BUFFER_DESC ibDesc{}; ibDesc.ByteWidth = (UINT)(indices.size() * sizeof(uint32_t));
    ibDesc.Usage = D3D11_USAGE_DEFAULT; ibDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
    ComPtr<ID3D11Buffer> ib;
    if(FAILED(device->CreateBuffer(&ibDesc, &ibInit, &ib))) { Log("ib failed"); g_status.close(); return; }

    // constant buffer
    D3D11_BUFFER_DESC cbDesc{}; cbDesc.ByteWidth = sizeof(CBData);
    cbDesc.Usage = D3D11_USAGE_DEFAULT; cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA cbInit{ &cb, 0, 0 };
    ComPtr<ID3D11Buffer> cbuffer;
    if(FAILED(device->CreateBuffer(&cbDesc, &cbInit, &cbuffer))) { Log("cb failed"); g_status.close(); return; }

    // shaders
    const char* vsCode =
        "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
        "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; };\n"
        "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; };\n"
        "VO main(VI i){ VO o; o.pos = mul(float4(i.pos,1.0), mvp); o.nrm = normalize(mul(float4(i.nrm,0.0), model).xyz); return o; }\n";
    const char* psCode =
        "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
        "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0):SV_Target { float3 L = normalize(lightDir.xyz); float d = max(dot(normalize(nrm), L), 0.0); return float4(baseColor.rgb * (0.35 + 0.65 * d), 1.0); }\n";

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if(!CompileShader(vsCode, "main", "vs_5_0", vsBlob, "vs")) { g_status.close(); return; }
    if(!CompileShader(psCode, "main", "ps_5_0", psBlob, "ps")) { g_status.close(); return; }

    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ComPtr<ID3D11VertexShader> vs;
    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs);
    ComPtr<ID3D11InputLayout> layout;
    device->CreateInputLayout(il, 3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout);
    ComPtr<ID3D11PixelShader> ps;
    device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);

    // rasterizer + depth state
    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs;
    device->CreateRasterizerState(&rsDesc, &rs);

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = TRUE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dsDesc.DepthFunc = D3D11_COMPARISON_LESS;
    ComPtr<ID3D11DepthStencilState> ds;
    device->CreateDepthStencilState(&dsDesc, &ds);

    // render
    float clearColor[4] = {0.10f, 0.12f, 0.15f, 1.0f};
    context->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
    context->ClearRenderTargetView(rtv.Get(), clearColor);
    context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    D3D11_VIEWPORT vp{}; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    context->RSSetViewports(1, &vp);
    context->RSSetState(rs.Get());
    context->OMSetDepthStencilState(ds.Get(), 0);

    context->IASetInputLayout(layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = sizeof(Vertex), offset = 0;
    context->IASetVertexBuffers(0, 1, vb.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    context->VSSetShader(vs.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, cbuffer.GetAddressOf());
    context->PSSetShader(ps.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, cbuffer.GetAddressOf());
    context->DrawIndexed((UINT)indices.size(), 0, 0);
    Log("draw done");

    // readback + png
    context->CopyResource(st.Get(), rt.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { Log("Map failed"); g_status.close(); return; }
    bool pngOk = WritePngRGBA(L"dx11_probe.png", W, H, (const unsigned char*)mapped.pData, mapped.RowPitch);
    context->Unmap(st.Get(), 0);
    Log(pngOk ? "png written OK" : "png write failed");
    Log("render probe end");
    g_status.close();
}

//! Skinned + animated model self-check: drives Player1.fbx through the reusable
//! System/Graphics skinned layer (SkinnedMesh + AnimationController + SkinnedRenderer,
//! Stage4 step 3). Renders two timestamps (dx11_skin_a.png / dx11_skin_b.png), a
//! bone-hue map (dx11_skin_bones.png), keeps the CPU diagnostics here, and checks
//! the AnimationController behavior numerically.
void RunDx11SkinProbe()
{
    g_status.open("dx11_skin_status.txt");
    Log("skin probe begin");

    const unsigned W = 160, H = 120;

    // ---- reusable asset + playback layer (new in Stage4 step 3) ----
    SkinnedMesh mesh;
    if(!mesh.Load("data/Game/Models/Player/Player1.fbx")) {
        Log(("skinnedmesh load fail: " + SkinnedMesh::LastError()).c_str()); g_status.close(); return;
    }
    const unsigned nv = mesh.VertexCount();
    const unsigned nb = mesh.BoneCount();
    Log(("skinned verts=" + std::to_string(nv) + " bones=" + std::to_string(nb)).c_str());
    const double dur = mesh.ClipDuration(0);
    Log(("clips=" + std::to_string(mesh.NumClips())).c_str());
    // E4-D: append real anim clips so CTL_CHECK can exercise multi-clip fade.
    bool la1 = mesh.LoadAnimation("data/Game/Models/Player/Anims/Idle.fbx");
    bool la2 = mesh.LoadAnimation("data/Game/Models/Player/Anims/Walk.fbx");
    bool la3 = mesh.LoadAnimation("data/Game/Models/Player/Anims/Lift.fbx");
    Log(("loadanim idle=" + std::to_string((int)la1) + " walk=" + std::to_string((int)la2) + " lift=" + std::to_string((int)la3) +
         " clips=" + std::to_string(mesh.NumClips())).c_str());

    AnimationController ctl;
    ctl.SetMesh(&mesh);
    ctl.Pause();   // probe renders absolute poses; behavior test drives it later

    // device (same path as static probe)
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 3, D3D11_SDK_VERSION, &device, &fl, &context);
    if(FAILED(hr)) { Log("D3D11CreateDevice failed"); g_status.close(); return; }
    Log("device created");

    D3D11_TEXTURE2D_DESC rtDesc{};
    rtDesc.Width = W; rtDesc.Height = H; rtDesc.MipLevels = 1; rtDesc.ArraySize = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rtDesc.SampleDesc.Count = 1;
    rtDesc.Usage = D3D11_USAGE_DEFAULT; rtDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt;
    if(FAILED(device->CreateTexture2D(&rtDesc, nullptr, &rt))) { Log("rt failed"); g_status.close(); return; }
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(rt.Get(), nullptr, &rtv);

    D3D11_TEXTURE2D_DESC dpDesc = rtDesc;
    dpDesc.Format = DXGI_FORMAT_D32_FLOAT;
    dpDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> depth;
    device->CreateTexture2D(&dpDesc, nullptr, &depth);
    ComPtr<ID3D11DepthStencilView> dsv;
    device->CreateDepthStencilView(depth.Get(), nullptr, &dsv);

    D3D11_TEXTURE2D_DESC stDesc = rtDesc;
    stDesc.Usage = D3D11_USAGE_STAGING; stDesc.BindFlags = 0; stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st;
    if(FAILED(device->CreateTexture2D(&stDesc, nullptr, &st))) { Log("staging failed"); g_status.close(); return; }

    // ---- reusable draw layer ----
    SkinnedRenderer& sk = SkinnedRenderer::Get();
    if(!sk.Init(device.Get(), context.Get())) { Log("SkinnedRenderer init FAILED"); g_status.close(); return; }
    const unsigned handle = sk.LoadMesh(&mesh);
    if(handle == 0) { Log("SkinnedRenderer LoadMesh FAILED"); g_status.close(); return; }
    Log(("renderer handle=" + std::to_string(handle) + " meshverts=" + std::to_string(sk.MeshCount())).c_str());

    D3D11_VIEWPORT vp{}; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;

    XMMATRIX view  = XMMatrixLookAtLH(XMVectorSet(0.0f, 1.5f, -4.0f, 1.0f), XMVectorSet(0.0f, 0.0f, 0.0f, 1.0f), XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    XMMATRIX proj  = XMMatrixPerspectiveFovLH(XMConvertToRadians(40.0f), (float)W / (float)H, 0.1f, 100.0f);
    XMMATRIX viewProj = view * proj;
    const XMMATRIX IDENT = XMMatrixIdentity();
    const XMFLOAT4 BASE(0.90f, 0.80f, 0.65f, 1.0f);

    struct Metric {
        long cov;     // strong-signal pixels (ad>24)
        double sumR; double cx; double cy;
        long cov2;    // any-change pixels (ad>6) - silhouette incl. shaded parts
        int x0, y0, x1, y1;    // silhouette bbox in pixels (ad>6)
    };

    // ---- Full-vertex statistics pass (all nv; CPU only, no draw) ----
    // Same split as before: raw span, head1500 stats, cluster/body classification,
    // post-palette*fit bounds and NDC-z ranges. Data now comes from SkinnedMesh +
    // the AnimationController palette (t=0) instead of probe-local structs.
    {
        auto Log3 = [&](const char* tag, const XMFLOAT3& mn, const XMFLOAT3& mx) {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "%s mn=[%.5f,%.5f,%.5f] mx=[%.5f,%.5f,%.5f] ext=[%.4f,%.4f,%.4f]",
                tag, mn.x, mn.y, mn.z, mx.x, mx.y, mx.z, mx.x-mn.x, mx.y-mn.y, mx.z-mn.z);
            Log(buf);
        };
        auto AddB = [](XMFLOAT3& mn, XMFLOAT3& mx, const XMVECTOR& v) {
            float x = XMVectorGetX(v), y = XMVectorGetY(v), z = XMVectorGetZ(v);
            if(x<mn.x) mn.x=x; if(y<mn.y) mn.y=y; if(z<mn.z) mn.z=z;
            if(x>mx.x) mx.x=x; if(y>mx.y) mx.y=y; if(z>mx.z) mx.z=z;
        };
        ctl.SetTime(0.0);
        const std::vector<XMFLOAT4X4>& palR = ctl.Palette();
        std::vector<XMMATRIX> pal0(nb);
        for(unsigned b = 0; b < nb; ++b) pal0[b] = XMLoadFloat4x4(&palR[b]);
        const std::vector<SkinnedMesh::Vertex>& verts = mesh.Vertices();
        const XMMATRIX modelFit = mesh.Fit();
        const unsigned headN = (nv < 1500u) ? nv : 1500u;
        XMVECTOR cH = XMVectorZero();
        for(unsigned k = 0; k < headN; ++k) cH = XMVectorAdd(cH, XMVectorSet(verts[k].px, verts[k].py, verts[k].pz, 0.0f));
        cH = XMVectorMultiply(cH, XMVectorReplicate(1.0f / (float)headN));
        XMFLOAT3 hC; XMStoreFloat3(&hC, cH);
        float headSpread = 0.0f;
        for(unsigned k = 0; k < headN; ++k) {
            XMVECTOR d = XMVectorSubtract(XMVectorSet(verts[k].px,verts[k].py,verts[k].pz,0.0f), cH);
            float r = XMVectorGetX(XMVector3Length(d));
            if(r > headSpread) headSpread = r;
        }
        XMFLOAT3 mnR{1e9f,1e9f,1e9f}, mxR{-1e9f,-1e9f,-1e9f};
        for(unsigned k = 0; k < nv; ++k) AddB(mnR, mxR, XMVectorSet(verts[k].px, verts[k].py, verts[k].pz, 0.0f));
        float span = mxR.x-mnR.x; if(mxR.y-mnR.y>span) span=mxR.y-mnR.y; if(mxR.z-mnR.z>span) span=mxR.z-mnR.z;
        {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "FULL nv=%u rawSpan=%.1f headN=%u headCent=[%.3f,%.3f,%.3f] headSpread=%.3f (%.4f%% of span)",
                nv, span, headN, hC.x, hC.y, hC.z, headSpread, 100.0*headSpread/(span>0?span:1.0f));
            Log(buf);
        }
        const float thr = 0.01f * span;
        unsigned nCluster = 0, nBone0 = 0;
        XMFLOAT3 mnC{1e9f,1e9f,1e9f}, mxC{-1e9f,-1e9f,-1e9f};   // cluster raw
        XMFLOAT3 mnB{1e9f,1e9f,1e9f}, mxB{-1e9f,-1e9f,-1e9f};   // body raw
        unsigned hist[8] = {0,0,0,0,0,0,0,0};    // raw radius from head-cent / span buckets
        XMFLOAT3 mnFPc{1e9f,1e9f,1e9f}, mxFPc{-1e9f,-1e9f,-1e9f}; // cluster post-palette*fit
        XMFLOAT3 mnFPb{1e9f,1e9f,1e9f}, mxFPb{-1e9f,-1e9f,-1e9f}; // body post-palette*fit
        float zminNdcC=1e9f, zmaxNdcC=-1e9f, zminNdcB=1e9f, zmaxNdcB=-1e9f;
        unsigned znC=0, znB=0;
        for(unsigned k = 0; k < nv; ++k) {
            XMVECTOR p = XMVectorSet(verts[k].px, verts[k].py, verts[k].pz, 0.0f);
            XMVECTOR d = XMVectorSubtract(p, cH);
            float r = XMVectorGetX(XMVector3Length(d));
            float frac = r / (span>0.0f?span:1.0f);
            if(frac < 0.001f) hist[0]++;
            else if(frac < 0.005f) hist[1]++;
            else if(frac < 0.01f) hist[2]++;
            else if(frac < 0.02f) hist[3]++;
            else if(frac < 0.05f) hist[4]++;
            else if(frac < 0.10f) hist[5]++;
            else if(frac < 0.50f) hist[6]++;
            else hist[7]++;
            if((verts[k].boneIdx[0] == 0) && (verts[k].boneWeight[0] >= 0.999f)) ++nBone0;
            bool isCluster = (r < thr);
            if(isCluster) { ++nCluster; AddB(mnC, mxC, p); }
            else          { AddB(mnB, mxB, p); }
            XMMATRIX M = pal0[verts[k].boneIdx[0]] * verts[k].boneWeight[0]
                       + pal0[verts[k].boneIdx[1]] * verts[k].boneWeight[1]
                       + pal0[verts[k].boneIdx[2]] * verts[k].boneWeight[2]
                       + pal0[verts[k].boneIdx[3]] * verts[k].boneWeight[3];
            XMVECTOR p1 = XMVector3Transform(p, M);
            XMVECTOR p2 = XMVector3Transform(p1, modelFit);
            if(isCluster) AddB(mnFPc, mxFPc, p2);
            else          AddB(mnFPb, mxFPb, p2);
            XMVECTOR p3 = XMVector4Transform(p2, viewProj);   // 4D for correct clip.w
            float w = XMVectorGetW(p3);
            if(w > 0.0001f) {
                float zn = XMVectorGetZ(p3) / w;
                if(isCluster) { ++znC; if(zn<zminNdcC)zminNdcC=zn; if(zn>zmaxNdcC)zmaxNdcC=zn; }
                else          { ++znB; if(zn<zminNdcB)zminNdcB=zn; if(zn>zmaxNdcB)zmaxNdcB=zn; }
            }
        }
        {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "COUNT cluster(<1%%span@headCent)=%u bone0dom(w>=.999)=%u body=%u",
                nCluster, nBone0, nv-nCluster);
            Log(buf);
            std::snprintf(buf, sizeof(buf), "RADHIST /span <.1%=.5%%=<1%%=<2%%=<5%%=<10%%=<50%%= >=50%% : %u/%u/%u/%u/%u/%u/%u/%u",
                hist[0],hist[1],hist[2],hist[3],hist[4],hist[5],hist[6],hist[7]);
            Log(buf);
        }
        Log3("FULL RAW all   ", mnR, mxR);
        Log3("FULL RAW cluster", mnC, mxC);
        Log3("FULL RAW body  ", mnB, mxB);
        Log3("FULL P2(cluster) palette*fit", mnFPc, mxFPc);
        Log3("FULL P2(body)    palette*fit", mnFPb, mxFPb);
        {
            char buf[256];
            std::snprintf(buf, sizeof(buf), "FULL NDC z cluster n=%u z=[%.3f,%.3f] | body n=%u z=[%.3f,%.3f]",
                znC, (znC?zminNdcC:0.f), (znC?zmaxNdcC:0.f), znB, (znB?zminNdcB:0.f), (znB?zmaxNdcB:0.f));
            Log(buf);
        }
    }

    auto RenderPose = [&](double t, const wchar_t* pngName, Metric& outM, bool diag, bool colorByBone = false) {
        ctl.SetTime(t);
        const std::vector<XMFLOAT4X4>& pal = ctl.Palette();
        const std::vector<SkinnedMesh::Vertex>& verts = mesh.Vertices();
        const XMMATRIX modelFit = mesh.Fit();

        if(diag) {
            char buf[512];
            // Joint internals are private to the layer now; palette stats replace
            // the old G/O/combos dumps (they were chain-selection diagnostics).
            bool anyNaN = false;
            for(size_t b = 0; b < pal.size(); ++b) {
                const float* cf = (const float*)&pal[b];
                for(int i = 0; i < 16; ++i) { if(!std::isfinite(cf[i])) anyNaN = true; }
            }
            const float* p0  = (const float*)&pal[0];
            const float* p13 = (pal.size() > 13) ? (const float*)&pal[13] : p0;
            std::snprintf(buf, sizeof(buf), "diag pal0=[%.2f,%.2f,%.2f,%.2f] pal13=[%.2f,%.2f,%.2f,%.2f] anyNaN=%d",
                p0[0], p0[5], p0[10], p0[15], p13[0], p13[5], p13[10], p13[15], (int)anyNaN);
            Log(buf);

            // Full-vertex diag (all nv). Also reports view-space depth: NDC z is
            // non-linear (LH, far=100), so z'~=0.97 at z_view~=4 was previously
            // misread as "far plane".
            float xmin = 1e9f, xmax = -1e9f, ymin = 1e9f, ymax = -1e9f, zmin = 1e9f, zmax = -1e9f;
            float vzs = 1e9f, vze = -1e9f;
            int wn = 0, wbad = 0, nan = 0;
            int dumpBad = 3, dumpGood = 3;    // sample vertex chains for both classes
            for(unsigned k = 0; k < nv; ++k) {
                const SkinnedMesh::Vertex& sv = verts[k];
                XMMATRIX M = XMLoadFloat4x4(&pal[sv.boneIdx[0]]) * sv.boneWeight[0]
                           + XMLoadFloat4x4(&pal[sv.boneIdx[1]]) * sv.boneWeight[1]
                           + XMLoadFloat4x4(&pal[sv.boneIdx[2]]) * sv.boneWeight[2]
                           + XMLoadFloat4x4(&pal[sv.boneIdx[3]]) * sv.boneWeight[3];
                XMVECTOR p = XMVectorSet(sv.px, sv.py, sv.pz, 1.0f);
                p = XMVector3Transform(p, M);
                p = XMVector3Transform(p, modelFit);
                XMVECTOR pv = XMVector3Transform(p, view);
                float vz = XMVectorGetZ(pv);
                if(vz < vzs) vzs = vz;
                if(vz > vze) vze = vz;
                // Apply proj to the VIEW-space vector (applying proj to the
                // fit-space vector directly here produced garbage wbad stats).
                XMVECTOR pp = XMVector4Transform(pv, proj);   // 4D: clip.w=z_view
                float pw = XMVectorGetW(pp);
                bool badW = (!std::isfinite(XMVectorGetW(pp)) || !std::isfinite(XMVectorGetX(pp)) || (pw <= 0.0001f));
                {
                    bool want = badW ? (dumpBad > 0) : (dumpGood > 0);
                    if(want) {
                        if(badW) --dumpBad; else --dumpGood;
                        XMFLOAT3 r(sv.px, sv.py, sv.pz), f, vv;
                        XMStoreFloat3(&f, p); XMStoreFloat3(&vv, pv);
                        char db[256];
                        std::snprintf(db, sizeof(db), "%s k=%u w=[%.5f,%.5f,%.5f,%.5f] raw=[%.2f,%.2f,%.2f] fit=[%.3f,%.3f,%.3f] view=[%.3f,%.3f,%.3f] clipw=%.4f",
                            badW ? "WBAD" : "WOK", k, sv.boneWeight[0], sv.boneWeight[1], sv.boneWeight[2], sv.boneWeight[3],
                            r.x, r.y, r.z, f.x, f.y, f.z, vv.x, vv.y, vv.z, pw);
                        Log(db);
                    }
                }
                if(badW) { ++wbad; continue; }
                ++wn;
                float x = XMVectorGetX(pp) / pw;
                float y = XMVectorGetY(pp) / pw;
                float z = XMVectorGetZ(pp) / pw;
                if(x < xmin) xmin = x;
                if(x > xmax) xmax = x;
                if(y < ymin) ymin = y;
                if(y > ymax) ymax = y;
                if(z < zmin) zmin = z;
                if(z > zmax) zmax = z;
            }
            std::snprintf(buf, sizeof(buf), "diag skin FULL nv=%u wn=%d wbad=%d nan=%d x=[%.2f,%.2f] y=[%.2f,%.2f] z=[%.3f,%.3f] viewz=[%.2f,%.2f]",
                nv, wn, wbad, nan, xmin, xmax, ymin, ymax, zmin, zmax, vzs, vze);
            Log(buf);
        }

        // Draw through the reusable layer. Chain inside SkinnedRenderer (fixed):
        // raw * palette(4-bone) * mesh-fit * model(=identity here) * viewProj.
        sk.SetDebugColorByBone(colorByBone);
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
        float clearColor[4] = {0.10f, 0.12f, 0.15f, 1.0f};
        context->ClearRenderTargetView(rtv.Get(), clearColor);
        context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        context->RSSetViewports(1, &vp);
        sk.Draw(handle, pal, IDENT, BASE, view, proj);

        context->CopyResource(st.Get(), rt.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { Log("Map failed"); return; }

        const unsigned char* px = (const unsigned char*)mapped.pData;
        outM = Metric{};
        outM.x0 = 1000000; outM.y0 = 1000000; outM.x1 = -1; outM.y1 = -1;
        int maxDelta = 0, faint = 0;
        for(unsigned y = 0; y < H; ++y) {
            const unsigned char* row = px + (size_t)y * mapped.RowPitch;
            for(unsigned x = 0; x < W; ++x) {
                int r = row[x*4+0], g = row[x*4+1], bch = row[x*4+2];
                int dr = r - 26, dg = g - 31, db = bch - 38;
                int ad = (dr<0?-dr:dr) + (dg<0?-dg:dg) + (db<0?-db:db);
                if(ad > maxDelta) maxDelta = ad;
                if(ad >= 1 && ad <= 24) ++faint;
                if(ad > 6) {
                    ++outM.cov2;
                    if((int)x < outM.x0) outM.x0 = (int)x;
                    if((int)x > outM.x1) outM.x1 = (int)x;
                    if((int)y < outM.y0) outM.y0 = (int)y;
                    if((int)y > outM.y1) outM.y1 = (int)y;
                }
                if(ad > 24) {
                    ++outM.cov;
                    outM.sumR += r;
                    outM.cx += x;
                    outM.cy += y;
                }
            }
        }
        if(diag) {
            char b2[64];
            unsigned cxp = W / 2, cyp = H / 2;
            const unsigned char* cp = px + (size_t)cyp * mapped.RowPitch + cxp * 4;
            std::snprintf(b2, sizeof(b2), "center rgb=%d,%d,%d maxDelta=%d faint=%d stride=%u nv=%u idx=%u",
                cp[0], cp[1], cp[2], maxDelta, faint, 48u /*sizeof(ClipVertex) in layer*/, nv, mesh.IndexCount());
            Log(b2);
        }
        bool pngOk = WritePngRGBA(pngName, W, H, px, mapped.RowPitch);
        context->Unmap(st.Get(), 0);
        if(!pngOk) { Log("png write failed for a png"); }
    };

    Metric mA{}, mB{}, mC{};
    RenderPose(0.0, L"dx11_skin_a.png", mA, true);
    RenderPose(dur * 0.5, L"dx11_skin_b.png", mB, false);
    RenderPose(0.0, L"dx11_skin_bones.png", mC, false, true);   // top-bone hue skinning map

    {
        std::string sa = "poseA coverage=" + std::to_string(mA.cov) +
                         " anyPix=" + std::to_string(mA.cov2) +
                         " bbox=[" + std::to_string(mA.x0) + "," + std::to_string(mA.y0) +
                         "," + std::to_string(mA.x1) + "," + std::to_string(mA.y1) + "]" +
                         " sumR=" + std::to_string((long)mA.sumR) +
                         " cx=" + std::to_string((long)mA.cx) +
                         " cy=" + std::to_string((long)mA.cy);
        std::string sb = "poseB coverage=" + std::to_string(mB.cov) +
                         " anyPix=" + std::to_string(mB.cov2) +
                         " bbox=[" + std::to_string(mB.x0) + "," + std::to_string(mB.y0) +
                         "," + std::to_string(mB.x1) + "," + std::to_string(mB.y1) + "]" +
                         " sumR=" + std::to_string((long)mB.sumR) +
                         " cx=" + std::to_string((long)mB.cx) +
                         " cy=" + std::to_string((long)mB.cy);
        std::string sc = "duration=" + std::to_string((long)dur) + " bones=" + std::to_string(nb);
        Log(sa.c_str()); Log(sb.c_str()); Log(sc.c_str());
        long covDiff = mB.cov - mA.cov;
        if(covDiff < 0) covDiff = -covDiff;
        double cxDiff = mB.cx - mA.cx; if(cxDiff < 0) cxDiff = -cxDiff;
        double cyDiff = mB.cy - mA.cy; if(cyDiff < 0) cyDiff = -cxDiff;
        std::string res = "coverageDiff=" + std::to_string(covDiff) +
                          " cx=" + std::to_string((long)cxDiff) +
                          " cy=" + std::to_string((long)cyDiff);
        Log(res.c_str());
    }

    // ---- AnimationController behavior checks (numeric, no draw) ----
    bool ctlOk = true;
    {
        char buf[160];
        // playback speed 1: dt advances time 1:1
        ctl.Play(); ctl.SetSpeed(1.0f); ctl.SetTime(0.0);
        double t0 = ctl.Time(); ctl.Advance(0.5f);
        bool ok1 = std::fabs(ctl.Time() - (t0 + 0.5)) < 1e-3;
        std::snprintf(buf, sizeof(buf), "ctl speed1.0: t=%.3f -> %.3f (expect +0.5)", t0, ctl.Time());
        Log(buf);
        // playback speed 2: dt advances time 2:1
        ctl.SetSpeed(2.0f); t0 = ctl.Time(); ctl.Advance(0.5f);
        bool ok2 = std::fabs(ctl.Time() - (t0 + 1.0)) < 1e-3;
        std::snprintf(buf, sizeof(buf), "ctl speed2.0: t=%.3f -> %.3f (expect +1.0)", t0, ctl.Time());
        Log(buf);
        // loop: time past duration wraps (speed reset to 1.0 first)
        ctl.SetSpeed(1.0f); ctl.SetLoop(true); ctl.SetTime(dur * 0.98);
        double tb = ctl.Time(); ctl.Advance(0.2f);
        double expectWrap = tb + 0.2 - dur;
        bool ok3 = std::fabs(ctl.Time() - expectWrap) < 1e-3;
        std::snprintf(buf, sizeof(buf), "ctl loop: t=%.3f +0.2 -> %.3f (wrapped, expect %.3f)", tb, ctl.Time(), expectWrap);
        Log(buf);
        // pause: time frozen
        ctl.Pause(); double tp = ctl.Time(); ctl.Advance(1.0f);
        bool ok4 = (ctl.Time() == tp) && !ctl.IsPlaying();
        std::snprintf(buf, sizeof(buf), "ctl pause: frozen at t=%.3f (playing=%d)", tp, (int)ctl.IsPlaying());
        Log(buf);
        // clip selection (Player1 typically has one clip; switch to last and back)
        unsigned ncl = mesh.NumClips();
        ctl.SetClip(0, true); ctl.Play();
        bool ok5 = (ctl.Clip() == 0);
        if(ncl >= 2) { ctl.SetClip(ncl - 1, false); ok5 = ok5 && (ctl.Clip() == ncl - 1); }
        std::snprintf(buf, sizeof(buf), "ctl clip select: clips=%u clip=%u", ncl, ctl.Clip());
        Log(buf);
        // E4-D: FadeTo must build a real blend - the mid palette has to be
        // distinct from BOTH endpoints and the endpoints from each other.
        bool ok6 = true;
        if(ncl >= 2) {
            auto dsum = [](const std::vector<XMFLOAT4X4>& a, const std::vector<XMFLOAT4X4>& b) {
                if(a.size() != b.size() || a.empty()) return 0.0;
                double s = 0.0;
                for(size_t i = 0; i < a.size(); ++i)
                    s += std::fabs(a[i]._11-b[i]._11) + std::fabs(a[i]._22-b[i]._22) +
                         std::fabs(a[i]._33-b[i]._33) + std::fabs(a[i]._41-b[i]._41) +
                         std::fabs(a[i]._42-b[i]._42) + std::fabs(a[i]._43-b[i]._43);
                return s;
            };
            ctl.SetClip(0, true);   ctl.Update(0.0f); auto palA = ctl.Palette();
            ctl.FadeTo(ncl - 1, true, 1.0);
            ctl.Update(0.5f);       auto palM = ctl.Palette();
            ctl.Update(0.6f);       auto palB = ctl.Palette();
            double dAM = dsum(palA, palM), dMB = dsum(palM, palB), dAB = dsum(palA, palB);
            ok6 = (dAM > 5e-2 && dMB > 5e-2 && dAB > 5e-2);
            std::snprintf(buf, sizeof(buf), "ctl fadeTo blend: clips=%u |A-M|=%.4f |M-B|=%.4f |A-B|=%.4f",
                          ncl, dAM, dMB, dAB);
            Log(buf);
        }
        ctl.SetClip(0, true);
        ctlOk = ok1 && ok2 && ok3 && ok4 && ok5 && ok6;
        std::snprintf(buf, sizeof(buf), "CTL_CHECK speed1=%d speed2=%d loop=%d pause=%d clip=%d fade=%d",
            (int)ok1, (int)ok2, (int)ok3, (int)ok4, (int)ok5, (int)ok6);
        Log(buf);
    }

    {
        // Explicit gate: coherent body silhouette at pose0 (bbox size + any-change
        // area), body visible at poseB, and the silhouette centroid moved by the
        // animation. Replaces the old weak coverage-only judgement.
        long bwA = mA.x1 - mA.x0, bhA = mA.y1 - mA.y0;
        long bwB = mB.x1 - mB.x0, bhB = mB.y1 - mB.y0;
        double cA = (mA.cov2 > 0) ? (mA.cx / (double)mA.cov2) : 0.0;
        double cB = (mB.cov2 > 0) ? (mB.cx / (double)mB.cov2) : 0.0;
        bool shapeOk = (mA.cov2 > 500) && (bwA >= 25) && (bhA >= 25) &&
                       (mB.cov2 > 500) && (bwB >= 25) && (bhB >= 25);
        double cenMove = 0.0;
        if(mA.cov2 > 0 && mB.cov2 > 0) {
            double ax = mA.cx / (double)mA.cov2, ay = mA.cy / (double)mA.cov2;
            double bx = mB.cx / (double)mB.cov2, by = mB.cy / (double)mB.cov2;
            cenMove = sqrt((ax-bx)*(ax-bx) + (ay-by)*(ay-by));
        }
        char buf[128];
        std::snprintf(buf, sizeof(buf), "SILHOUETTE poseA bbox=%ldx%ld poseB bbox=%ldx%ld centroidMove=%.1fpx",
            (long)bwA, (long)bhA, (long)bwB, (long)bhB, cenMove);
        Log(buf);
        bool animOk = (cenMove > 2.0);
        bool bonesOk = (mC.cov2 > 500);
        Log((std::string("SKIN_PROBE ") + ((shapeOk && animOk && bonesOk && ctlOk) ? "PASS" : "FAIL")).c_str());
    }

    Log("skin probe end");
    g_status.close();
}

//! Particle-system self-check using the reusable ParticleSystem class.
//! Renders frame A (t=0) and frame B (after 0.5s) to an offscreen RT and reports
//! coverage + centroid to prove the production class renders, moves under gravity
//! and changes over time. Run with --particle-probe.
void RunParticleProbe()
{
    g_status.open("particle_probe_status.txt");
    Log("particle probe begin");

    const unsigned W = 160, H = 120;
    const int N = 240;

    ParticleSystem sys;
    if(!sys.Initialize(1024)) { Log("ParticleSystem init failed"); g_status.close(); return; }
    ParticleConfig cfg;
    cfg.burstCount = N;   // defaults already match the validated warm-fire preset
    sys.SetConfig(cfg);

    // ---- device (same path as static probe) ----
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 3, D3D11_SDK_VERSION, &device, &fl, &context);
    if(FAILED(hr)) { Log("D3D11CreateDevice failed"); g_status.close(); return; }
    Log("device created");

    // render target + staging readback (particles are additive, no depth needed)
    D3D11_TEXTURE2D_DESC rtDesc{};
    rtDesc.Width = W; rtDesc.Height = H; rtDesc.MipLevels = 1; rtDesc.ArraySize = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rtDesc.SampleDesc.Count = 1;
    rtDesc.Usage = D3D11_USAGE_DEFAULT; rtDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt;
    if(FAILED(device->CreateTexture2D(&rtDesc, nullptr, &rt))) { Log("rt failed"); g_status.close(); return; }
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(rt.Get(), nullptr, &rtv);

    D3D11_TEXTURE2D_DESC stDesc = rtDesc;
    stDesc.Usage = D3D11_USAGE_STAGING; stDesc.BindFlags = 0; stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st;
    if(FAILED(device->CreateTexture2D(&stDesc, nullptr, &st))) { Log("staging failed"); g_status.close(); return; }

    // camera (front-facing), basis handed to ParticleSystem for billboards
    XMVECTOR eye = XMVectorSet(0.0f, 0.0f, -6.0f, 1.0f);
    XMVECTOR tgt = XMVectorSet(0.0f, 0.0f,  0.0f, 1.0f);
    XMVECTOR upv = XMVectorSet(0.0f, 1.0f,  0.0f, 1.0f);
    XMMATRIX view = XMMatrixLookAtLH(eye, tgt, upv);
    XMMATRIX proj = XMMatrixPerspectiveFovLH(XMConvertToRadians(40.0f), (float)W / (float)H, 0.1f, 100.0f);
    XMMATRIX viewProj = view * proj;

    XMVECTOR f = XMVector3Normalize(XMVectorSubtract(tgt, eye));
    XMVECTOR r = XMVector3Normalize(XMVector3Cross(upv, f));
    XMVECTOR u = XMVector3Cross(f, r);
    XMFLOAT4 fr, ur;
    XMStoreFloat4(&fr, r);
    XMStoreFloat4(&ur, u);
    XMFLOAT3 camRight(fr.x, fr.y, fr.z);
    XMFLOAT3 camUp(ur.x, ur.y, ur.z);

    D3D11_VIEWPORT vp{}; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;

    struct Metric { long cov; double sumB; double cx; double cy; };

    auto Render = [&](const wchar_t* pngName, Metric& outM) {
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        float clearColor[4] = {0.10f, 0.12f, 0.15f, 1.0f};
        context->ClearRenderTargetView(rtv.Get(), clearColor);
        context->RSSetViewports(1, &vp);

        sys.Render(device.Get(), context.Get(), viewProj, camRight, camUp);

        context->CopyResource(st.Get(), rt.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { Log("Map failed"); return; }

        const unsigned char* px = (const unsigned char*)mapped.pData;
        outM = Metric{};
        for(unsigned y = 0; y < H; ++y) {
            const unsigned char* row = px + (size_t)y * mapped.RowPitch;
            for(unsigned x = 0; x < W; ++x) {
                int rr = row[x*4+0], gg = row[x*4+1], bch = row[x*4+2];
                int dr = rr - 26, dg = gg - 31, db = bch - 38;
                int ad = (dr<0?-dr:dr) + (dg<0?-dg:dg) + (db<0?-db:db);
                if(ad > 24) {
                    ++outM.cov;
                    outM.sumB += (rr + gg + bch);
                    outM.cx += x;
                    outM.cy += y;
                }
            }
        }
        bool pngOk = WritePngRGBA(pngName, W, H, px, mapped.RowPitch);
        context->Unmap(st.Get(), 0);
        if(!pngOk) { Log("png write failed"); }
    };

    Metric mA{}, mB{};
    sys.Emit(XMFLOAT3(0.0f, 0.0f, 0.0f));
    Render(L"particle_a.png", mA);
    sys.Update(0.5f);
    Render(L"particle_b.png", mB);
    {
        std::string ac = "frameA active=" + std::to_string((long)sys.ActiveCount());
        Log(ac.c_str());
    }
    sys.Update(0.5f);
    {
        std::string ac = "after +0.5s active=" + std::to_string((long)sys.ActiveCount());
        Log(ac.c_str());
    }

    {
        std::string sa = "frameA coverage=" + std::to_string(mA.cov) +
                         " sumB=" + std::to_string((long)mA.sumB) +
                         " cx=" + std::to_string((long)mA.cx) +
                         " cy=" + std::to_string((long)mA.cy);
        std::string sb = "frameB coverage=" + std::to_string(mB.cov) +
                         " sumB=" + std::to_string((long)mB.sumB) +
                         " cx=" + std::to_string((long)mB.cx) +
                         " cy=" + std::to_string((long)mB.cy);
        long covDiff = mB.cov - mA.cov; if(covDiff < 0) covDiff = -covDiff;
        double cyA = mA.cov ? (mA.cy / (double)mA.cov) : 0.0;
        double cyB = mB.cov ? (mB.cy / (double)mB.cov) : 0.0;
        long cyShift = (long)(cyB - cyA);
        std::string res = "covDiff=" + std::to_string(covDiff) +
                          " cyShift=" + std::to_string(cyShift) +
                          " gravityDown=" + (cyShift > 0 ? "YES" : "NO");
        Log(sa.c_str()); Log(sb.c_str()); Log(res.c_str());
    }

    // ---- ParticleManager continuous-emitter path (seam) self-check ----
    {
        ParticleManager& mgr = ParticleManager::Get();
        mgr.Enable(device.Get());
        int h = mgr.Load("data/Sample/Effects/MagicFire1.efkefc");
        int inst = mgr.Play(h, 0.0, 0.0, 0.0, 1.0);

        auto RenderMgr = [&](const wchar_t* pngName, Metric& outM) {
            context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
            float clearColor[4] = {0.10f, 0.12f, 0.15f, 1.0f};
            context->ClearRenderTargetView(rtv.Get(), clearColor);
            context->RSSetViewports(1, &vp);
            mgr.Render(device.Get(), context.Get(), viewProj, camRight, camUp);

            context->CopyResource(st.Get(), rt.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if(FAILED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { Log("Map failed"); return; }
            const unsigned char* px = (const unsigned char*)mapped.pData;
            outM = Metric{};
            for(unsigned y = 0; y < H; ++y) {
                const unsigned char* row = px + (size_t)y * mapped.RowPitch;
                for(unsigned x = 0; x < W; ++x) {
                    int rr = row[x*4+0], gg = row[x*4+1], bch = row[x*4+2];
                    int dr = rr - 26, dg = gg - 31, db = bch - 38;
                    int ad = (dr<0?-dr:dr) + (dg<0?-dg:dg) + (db<0?-db:db);
                    if(ad > 24) { ++outM.cov; outM.cx += x; outM.cy += y; }
                }
            }
            bool ok = WritePngRGBA(pngName, W, H, px, mapped.RowPitch);
            context->Unmap(st.Get(), 0);
            if(!ok) { Log("mgr png write failed"); }
        };

        const float dt = 0.033f;
        for(int i = 0; i < 10; ++i) { mgr.Update(dt); }
        Metric m1{}, m2{};
        RenderMgr(L"particle_mgr_a.png", m1);
        mgr.SetPos(inst, 3.0, 0.0, 0.0);              // emitter follows to +x
        for(int i = 0; i < 10; ++i) { mgr.Update(dt); }
        RenderMgr(L"particle_mgr_b.png", m2);
        long cx1 = m1.cov ? (long)(m1.cx / (double)m1.cov) : 0;
        long cx2 = m2.cov ? (long)(m2.cx / (double)m2.cov) : 0;
        long cxMove = cx2 - cx1;

        mgr.Stop(inst);
        for(int i = 0; i < 60; ++i) { mgr.Update(dt); }   // ~2s > lifetime
        long afterStop = (long)mgr.ActiveCount();

        std::string s = "mgr covA=" + std::to_string(m1.cov) + " covB=" + std::to_string(m2.cov) +
                        " cxMoveRight=" + std::to_string(cxMove) +
                        " follow=" + (cxMove > 5 ? "YES" : "NO") +
                        " afterStopActive=" + std::to_string(afterStop) +
                        " stopOK=" + (afterStop == 0 ? "YES" : "NO");
        Log(s.c_str());
        mgr.Disable();
    }

    Log("particle probe end");
    g_status.close();
}

//! Texture-pipeline self-check: GDI+ PNG decode -> D3D11 SRV -> unlit textured
//! full-screen quad. Verifies the sampled texture matches the decoded bytes (center
//! texel correlation, gold hue R>B, and non-constant spread). Run with --texture-probe.
void RunTextureProbe()
{
    g_status.open("texture_probe_status.txt");
    Log("texture probe begin");

    const unsigned W = 160, H = 120;

    std::vector<unsigned char> alb;
    unsigned aw = 0, ah = 0;
    if(!LoadTextureRGBA(L"data\\Sample\\Coin\\textures\\Coin_Gold_albedo.png", alb, aw, ah)) {
        Log("albedo decode failed"); g_status.close(); return;
    }
    {
        std::string s = "albedo decoded " + std::to_string(aw) + "x" + std::to_string(ah);
        Log(s.c_str());
    }

    // CPU reference: average of a 3x3 block around the center texel
    int cR = 0, cG = 0, cB = 0, cCnt = 0;
    for(int dy = -1; dy <= 1; ++dy) {
        for(int dx = -1; dx <= 1; ++dx) {
            unsigned x = aw / 2 + dx, y = ah / 2 + dy;
            size_t idx = ((size_t)y * aw + x) * 4;
            cR += alb[idx + 0]; cG += alb[idx + 1]; cB += alb[idx + 2]; ++cCnt;
        }
    }
    cR /= cCnt; cG /= cCnt; cB /= cCnt;
    {
        std::string s = "cpuCenter rgb=" + std::to_string(cR) + "," + std::to_string(cG) + "," + std::to_string(cB);
        Log(s.c_str());
    }

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 3, D3D11_SDK_VERSION, &device, &fl, &context);
    if(FAILED(hr)) { Log("D3D11CreateDevice failed"); g_status.close(); return; }
    Log("device created");

    // source texture + SRV
    D3D11_TEXTURE2D_DESC texDesc{};
    texDesc.Width = aw; texDesc.Height = ah; texDesc.MipLevels = 1; texDesc.ArraySize = 1;
    texDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; texDesc.SampleDesc.Count = 1;
    texDesc.Usage = D3D11_USAGE_DEFAULT; texDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA texInit{ alb.data(), aw * 4, 0 };
    ComPtr<ID3D11Texture2D> tex;
    if(FAILED(device->CreateTexture2D(&texDesc, &texInit, &tex))) { Log("texture create failed"); g_status.close(); return; }
    ComPtr<ID3D11ShaderResourceView> srv;
    if(FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, &srv))) { Log("srv failed"); g_status.close(); return; }

    // render target + staging
    D3D11_TEXTURE2D_DESC rtDesc{};
    rtDesc.Width = W; rtDesc.Height = H; rtDesc.MipLevels = 1; rtDesc.ArraySize = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rtDesc.SampleDesc.Count = 1;
    rtDesc.Usage = D3D11_USAGE_DEFAULT; rtDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt;
    if(FAILED(device->CreateTexture2D(&rtDesc, nullptr, &rt))) { Log("rt failed"); g_status.close(); return; }
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(rt.Get(), nullptr, &rtv);
    D3D11_TEXTURE2D_DESC stDesc = rtDesc;
    stDesc.Usage = D3D11_USAGE_STAGING; stDesc.BindFlags = 0; stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st;
    if(FAILED(device->CreateTexture2D(&stDesc, nullptr, &st))) { Log("staging failed"); g_status.close(); return; }

    // full-screen quad in NDC, uv maps image top to screen top
    struct QV { float x, y, z, u, v; };
    const QV quad[6] = {
        {-1,-1,0, 0.0f,1.0f}, { 1,-1,0, 1.0f,1.0f}, { 1, 1,0, 1.0f,0.0f},
        {-1,-1,0, 0.0f,1.0f}, { 1, 1,0, 1.0f,0.0f}, {-1, 1,0, 0.0f,0.0f},
    };
    D3D11_SUBRESOURCE_DATA qInit{ quad, 0, 0 };
    D3D11_BUFFER_DESC qbDesc{}; qbDesc.ByteWidth = sizeof(quad);
    qbDesc.Usage = D3D11_USAGE_DEFAULT; qbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ComPtr<ID3D11Buffer> qb;
    if(FAILED(device->CreateBuffer(&qbDesc, &qInit, &qb))) { Log("quad vb failed"); g_status.close(); return; }

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ComPtr<ID3D11SamplerState> ss;
    if(FAILED(device->CreateSamplerState(&sampDesc, &ss))) { Log("sampler failed"); g_status.close(); return; }

    const char* vsCode =
        "struct VI { float3 pos:POSITION; float2 uv:TEXCOORD0; };\n"
        "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
        "VO main(VI i){ VO o; o.pos = float4(i.pos,1.0); o.uv = i.uv; return o; }\n";
    const char* psCode =
        "Texture2D albedo : register(t0);\n"
        "SamplerState sm : register(s0);\n"
        "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
        "float4 main(VO i):SV_Target { float3 c = albedo.Sample(sm, i.uv).rgb; return float4(c,1.0); }\n";

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if(!CompileShader(vsCode, "main", "vs_5_0", vsBlob, "tex vs")) { g_status.close(); return; }
    if(!CompileShader(psCode, "main", "ps_5_0", psBlob, "tex ps")) { g_status.close(); return; }
    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11InputLayout> layout;
    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs);
    if(FAILED(device->CreateInputLayout(il, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout))) { Log("tex layout failed"); g_status.close(); return; }
    ComPtr<ID3D11PixelShader> ps;
    device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);

    context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
    float clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    context->ClearRenderTargetView(rtv.Get(), clearColor);
    D3D11_VIEWPORT vp{}; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    context->RSSetViewports(1, &vp);

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs;
    device->CreateRasterizerState(&rsDesc, &rs);
    context->RSSetState(rs.Get());

    context->IASetInputLayout(layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = (UINT)sizeof(QV), offset = 0;
    context->IASetVertexBuffers(0, 1, qb.GetAddressOf(), &stride, &offset);
    context->VSSetShader(vs.Get(), nullptr, 0);
    context->PSSetShader(ps.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, srv.GetAddressOf());
    context->PSSetSamplers(0, 1, ss.GetAddressOf());
    context->Draw(6, 0);

    context->CopyResource(st.Get(), rt.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { Log("Map failed"); g_status.close(); return; }

    const unsigned char* px = (const unsigned char*)mapped.pData;
    // rendered center 3x3 average
    int rr = 0, gg = 0, bb = 0;
    for(int dy = -1; dy <= 1; ++dy) {
        for(int dx = -1; dx <= 1; ++dx) {
            const unsigned char* p = px + (size_t)(H/2 + dy) * mapped.RowPitch + (size_t)(W/2 + dx) * 4;
            rr += p[0]; gg += p[1]; bb += p[2];
        }
    }
    rr /= 9; gg /= 9; bb /= 9;

    // overall spread of R across the image (proves sampled texture, not a solid color)
    int rmin = 255, rmax = 0;
    for(unsigned y = 0; y < H; y += 4) {
        const unsigned char* row = px + (size_t)y * mapped.RowPitch;
        for(unsigned x = 0; x < W; x += 4) {
            int r = row[x*4+0];
            if(r < rmin) rmin = r;
            if(r > rmax) rmax = r;
        }
    }
    int spread = rmax - rmin;

    long dR = rr - cR, dG = gg - cG, dB = bb - cB;
    if(dR < 0) dR = -dR; if(dG < 0) dG = -dG; if(dB < 0) dB = -dB;

    {
        std::string s = "renderCenter rgb=" + std::to_string(rr) + "," + std::to_string(gg) + "," + std::to_string(bb);
        Log(s.c_str());
    }
    {
        std::string s = "centerDelta=" + std::to_string(dR) + "," + std::to_string(dG) + "," + std::to_string(dB) +
                        " spread=" + std::to_string(spread) +
                        " goldOrder=" + (rr > bb ? "YES" : "NO") +
                        " sampleOK=" + (dR + dG + dB < 120 ? "YES" : "NO");
        Log(s.c_str());
    }
    bool pngOk = WritePngRGBA(L"texture_probe.png", W, H, px, mapped.RowPitch);
    context->Unmap(st.Get(), 0);
    Log(pngOk ? "png written OK" : "png write failed");
    Log("texture probe end");
    g_status.close();
}

//! PBR-material self-check: albedo+roughness+metallic maps (GDI+) shaded with
//! Cook-Torrance GGX over a UV-mapped quad (uv -> dome normal), offscreen RT, readback.
//! Verifies a localized specular highlight (maxLum/avgLum) over a spatially varying
//! lit surface. Run with --pbr-probe.
void RunPbrProbe()
{
    g_status.open("pbr_probe_status.txt");
    Log("pbr probe begin");

    const unsigned W = 160, H = 120;

    // decode maps
    std::vector<unsigned char> alb, rgh, mtm;
    unsigned aw = 0, ah = 0, rw = 0, rh = 0, mw = 0, mh = 0;
    if(!LoadTextureRGBA(L"data\\Sample\\Coin\\textures\\Coin_Gold_albedo.png", alb, aw, ah)) { Log("albedo decode fail"); g_status.close(); return; }
    if(!LoadTextureRGBA(L"data\\Sample\\Coin\\textures\\Coin_Gold_rough.png",  rgh, rw, rh)) { Log("rough decode fail");  g_status.close(); return; }
    if(!LoadTextureRGBA(L"data\\Sample\\Coin\\textures\\Coin_Gold_metalness.png", mtm, mw, mh)) { Log("metal decode fail"); g_status.close(); return; }
    {
        auto AvgR = [](const std::vector<unsigned char>& v) {
            unsigned long long s = 0; size_t n = 0;
            for(size_t i = 0; i < v.size(); i += 4) { s += v[i]; ++n; }
            return n ? (int)(s / n) : 0;
        };
        std::string s = "maps albedoAvgR=" + std::to_string(AvgR(alb)) +
                        " roughAvgR=" + std::to_string(AvgR(rgh)) +
                        " metalAvgR=" + std::to_string(AvgR(mtm));
        Log(s.c_str());
    }

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                   levels, 3, D3D11_SDK_VERSION, &device, &fl, &context);
    if(FAILED(hr)) { Log("D3D11CreateDevice failed"); g_status.close(); return; }
    Log("device created");

    auto MakeSrv = [&](const std::vector<unsigned char>& px, unsigned w, unsigned h, ComPtr<ID3D11ShaderResourceView>& out) -> bool {
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w; d.Height = h; d.MipLevels = 1; d.ArraySize = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{ px.data(), w * 4, 0 };
        ComPtr<ID3D11Texture2D> tex;
        if(FAILED(device->CreateTexture2D(&d, &init, &tex))) { return false; }
        return SUCCEEDED(device->CreateShaderResourceView(tex.Get(), nullptr, &out));
    };
    ComPtr<ID3D11ShaderResourceView> albSrv, rghSrv, mtmSrv;
    if(!MakeSrv(alb, aw, ah, albSrv) || !MakeSrv(rgh, rw, rh, rghSrv) || !MakeSrv(mtm, mw, mh, mtmSrv)) { Log("srv fail"); g_status.close(); return; }

    // render target + staging
    D3D11_TEXTURE2D_DESC rtDesc{};
    rtDesc.Width = W; rtDesc.Height = H; rtDesc.MipLevels = 1; rtDesc.ArraySize = 1;
    rtDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; rtDesc.SampleDesc.Count = 1;
    rtDesc.Usage = D3D11_USAGE_DEFAULT; rtDesc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt;
    if(FAILED(device->CreateTexture2D(&rtDesc, nullptr, &rt))) { Log("rt failed"); g_status.close(); return; }
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(rt.Get(), nullptr, &rtv);
    D3D11_TEXTURE2D_DESC stDesc = rtDesc;
    stDesc.Usage = D3D11_USAGE_STAGING; stDesc.BindFlags = 0; stDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st;
    if(FAILED(device->CreateTexture2D(&stDesc, nullptr, &st))) { Log("staging failed"); g_status.close(); return; }

    // full-screen quad (clip space) with linear uv; PS derives a dome normal from uv
    struct QV { float x, y, z, u, v; };
    const QV quad[6] = {
        {-1,-1,0, 0.0f,0.0f}, { 1,-1,0, 1.0f,0.0f}, { 1, 1,0, 1.0f,1.0f},
        {-1,-1,0, 0.0f,0.0f}, { 1, 1,0, 1.0f,1.0f}, {-1, 1,0, 0.0f,1.0f},
    };
    D3D11_SUBRESOURCE_DATA qInit{ quad, 0, 0 };
    D3D11_BUFFER_DESC qbDesc{}; qbDesc.ByteWidth = sizeof(quad);
    qbDesc.Usage = D3D11_USAGE_DEFAULT; qbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ComPtr<ID3D11Buffer> qb;
    if(FAILED(device->CreateBuffer(&qbDesc, &qInit, &qb))) { Log("quad vb failed"); g_status.close(); return; }

    struct PBRCB { XMFLOAT4X4 viewProj; XMFLOAT4 lightDir; XMFLOAT4 eyePos; XMFLOAT4 lightColor; XMFLOAT4 ambient; };
    XMVECTOR lightDir = XMVector3Normalize(XMVectorSet(0.50f, 0.40f, 0.75f, 0.0f));   // upper, +z hemisphere
    PBRCB cb{};
    XMStoreFloat4x4(&cb.viewProj, XMMatrixIdentity());
    XMStoreFloat4(&cb.lightDir, lightDir);
    cb.eyePos = XMFLOAT4(0.0f, 0.0f, 3.0f, 1.0f);
    cb.lightColor = XMFLOAT4(1.0f, 1.0f, 1.0f, 1.0f);
    cb.ambient = XMFLOAT4(0.10f, 0.10f, 0.11f, 1.0f);
    D3D11_BUFFER_DESC cbDesc{}; cbDesc.ByteWidth = (UINT)sizeof(PBRCB);
    cbDesc.Usage = D3D11_USAGE_DEFAULT; cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SUBRESOURCE_DATA cbInit{ &cb, 0, 0 };
    ComPtr<ID3D11Buffer> cbuffer;
    if(FAILED(device->CreateBuffer(&cbDesc, &cbInit, &cbuffer))) { Log("cb failed"); g_status.close(); return; }

    const char* vsCode =
        "struct VI { float3 pos:POSITION; float2 uv:TEXCOORD0; };\n"
        "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
        "VO main(VI i){ VO o; o.pos = float4(i.pos,1.0); o.uv = i.uv; return o; }\n";
    const char* psCode =
        "cbuffer CB : register(b0) { float4x4 viewProj; float4 lightDir; float4 eyePos; float4 lightColor; float4 ambient; };\n"
        "Texture2D albedo : register(t0);\n"
        "Texture2D roughMap : register(t1);\n"
        "Texture2D metalMap : register(t2);\n"
        "SamplerState sm : register(s0);\n"
        "static const float PI = 3.14159265;\n"
        "float D_GGX(float NdotH,float r){ float a=r*r; float a2=a*a; float d=NdotH*NdotH*(a2-1.0)+1.0; d=PI*d*d; return a2/max(d,1e-5); }\n"
        "float V_Smith(float NdotV,float NdotL,float r){ float a=r*r; float ggxl=NdotV*sqrt(NdotL*NdotL*(a*a-1.0)+1.0); float ggxv=NdotL*sqrt(NdotV*NdotV*(a*a-1.0)+1.0); return 0.5/max(ggxl+ggxv+1e-5,1e-5); }\n"
        "float3 FSchlick(float3 F0,float u){ return F0+(1.0-F0)*pow(1.0-u,5.0); }\n"
        "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
        "float4 main(VO i):SV_Target {\n"
        " float2 uv=i.uv;\n"
        " float3 baseCol=albedo.Sample(sm,uv).rgb; float rough=clamp(roughMap.Sample(sm,uv).r,0.05,1.0); float metal=metalMap.Sample(sm,uv).r;\n"
        " float3 N=normalize(float3((uv.x-0.5)*1.6, (0.5-uv.y)*1.6, 1.0));\n"
        " float3 V=normalize(float3(0.0,0.0,1.0)); float3 L=normalize(lightDir.xyz); float3 H=normalize(L+V);\n"
        " float3 F0=lerp(0.04,baseCol,metal); float3 diffuse=baseCol*(1.0-metal);\n"
        " float NdotL=max(dot(N,L),0.0); float NdotV=max(dot(N,V),0.001); float NdotH=max(dot(N,H),0.0); float VdotH=max(dot(V,H),0.0);\n"
        " float3 F=FSchlick(F0,VdotH); float3 spec=F*D_GGX(NdotH,rough)*V_Smith(NdotV,NdotL,rough);\n"
        " float3 c=(diffuse/PI+spec)*NdotL*lightColor.rgb + ambient.rgb*baseCol;\n"
        " c=c/(1.0+c);\n"
        " return float4(pow(saturate(c),0.4545),1.0); }\n";

    ComPtr<ID3DBlob> vsBlob, psBlob;
    if(!CompileShader(vsCode, "main", "vs_5_0", vsBlob, "pbr vs")) { g_status.close(); return; }
    if(!CompileShader(psCode, "main", "ps_5_0", psBlob, "pbr ps")) { g_status.close(); return; }
    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11InputLayout> layout;
    device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs);
    if(FAILED(device->CreateInputLayout(il, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout))) { Log("pbr layout failed"); g_status.close(); return; }
    ComPtr<ID3D11PixelShader> ps;
    device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs;
    device->CreateRasterizerState(&rsDesc, &rs);
    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ComPtr<ID3D11SamplerState> ss;
    device->CreateSamplerState(&sampDesc, &ss);

    context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
    float clearColor[4] = {0.02f, 0.02f, 0.03f, 1.0f};
    context->ClearRenderTargetView(rtv.Get(), clearColor);
    D3D11_VIEWPORT vp{}; vp.Width = (float)W; vp.Height = (float)H; vp.MinDepth = 0.0f; vp.MaxDepth = 1.0f;
    context->RSSetViewports(1, &vp);
    context->RSSetState(rs.Get());
    context->IASetInputLayout(layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    UINT stride = (UINT)sizeof(QV), offset = 0;
    context->IASetVertexBuffers(0, 1, qb.GetAddressOf(), &stride, &offset);
    context->VSSetShader(vs.Get(), nullptr, 0);
    context->PSSetShader(ps.Get(), nullptr, 0);
    context->PSSetConstantBuffers(0, 1, cbuffer.GetAddressOf());
    ID3D11ShaderResourceView* srvs[3] = { albSrv.Get(), rghSrv.Get(), mtmSrv.Get() };
    context->PSSetShaderResources(0, 3, srvs);
    context->PSSetSamplers(0, 1, ss.GetAddressOf());
    context->Draw(6, 0);

    context->CopyResource(st.Get(), rt.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) { Log("Map failed"); g_status.close(); return; }
    const unsigned char* px = (const unsigned char*)mapped.pData;

    long covered = 0; double sumLum = 0.0; int maxLum = 0, minLum = 255, maxX = 0, maxY = 0;
    int maxR = 0, maxG = 0, maxB = 0;
    for(unsigned y = 0; y < H; ++y) {
        const unsigned char* row = px + (size_t)y * mapped.RowPitch;
        for(unsigned x = 0; x < W; ++x) {
            int r = row[x*4+0], g = row[x*4+1], b = row[x*4+2];
            int ad = (r-5<0?-(r-5):r-5) + (g-5<0?-(g-5):g-5) + (b-7<0?-(b-7):b-7);
            if(ad > 12) {
                ++covered;
                int lum = (int)(0.2126*r + 0.7152*g + 0.0722*b);
                sumLum += lum;
                if(lum > maxLum) { maxLum = lum; maxX = (int)x; maxY = (int)y; maxR = r; maxG = g; maxB = b; }
                if(lum < minLum) minLum = lum;
            }
        }
    }
    double avgLum = covered ? sumLum / covered : 0.0;
    double specRatio = avgLum > 0 ? maxLum / avgLum : 0.0;

    {
        std::string s = "covered=" + std::to_string(covered) +
                        " avgLum=" + std::to_string((int)avgLum) +
                        " maxLum=" + std::to_string(maxLum) +
                        " minLum=" + std::to_string(minLum) +
                        " peakRGB=" + std::to_string(maxR) + "," + std::to_string(maxG) + "," + std::to_string(maxB) +
                        " specRatio=" + std::to_string(specRatio);
        Log(s.c_str());
    }
    bool highlight = (covered > 8000) && (maxLum - minLum > 60);
    {
        std::string s = std::string("highlightOK=") + (highlight ? "YES" : "NO") + std::string(" (peak at ") + std::to_string(maxX) + "," + std::to_string(maxY) + ")";
        Log(s.c_str());
    }
    bool pngOk = WritePngRGBA(L"pbr_probe.png", W, H, px, mapped.RowPitch);
    context->Unmap(st.Get(), 0);
    Log(pngOk ? "png written OK" : "png write failed");
    Log("pbr probe end");
    g_status.close();
}

//! DX11 swapchain+present smoke test on a hidden popup window (Stage 4 groundwork).
//! Creates device(BGRA)+factory+swapchain, clears a known color, read-backs it, and
//! Presents several frames, verifying HRESULTs. Does not touch the live game loop.
//! Run with --swapchain-probe.
void RunSwapchainProbe()
{
    g_status.open("swapchain_probe_status.txt");
    Log("swapchain probe begin");

    static const wchar_t* kClass = L"KiloSwapchainProbeWnd";
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, kClass, L"swapchain probe", WS_POPUP,
                                0, 0, 160, 120, nullptr, nullptr, hInst, nullptr);
    if(hwnd == nullptr) { Log("CreateWindow failed"); g_status.close(); return; }
    Log("hidden window created");

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                   levels, 3, D3D11_SDK_VERSION, &device, &fl, &context);
    if(FAILED(hr)) { Log("D3D11CreateDevice failed"); DestroyWindow(hwnd); g_status.close(); return; }
    Log("device created (BGRA)");

    ComPtr<IDXGIDevice> dxgiDev;
    if(FAILED(device.As(&dxgiDev))) { Log("device.As IDXGIDevice failed"); DestroyWindow(hwnd); g_status.close(); return; }
    ComPtr<IDXGIAdapter> adapter;
    if(FAILED(dxgiDev->GetAdapter(&adapter))) { Log("GetAdapter failed"); DestroyWindow(hwnd); g_status.close(); return; }
    ComPtr<IDXGIFactory1> factory;
    if(FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) { Log("GetParent factory failed"); DestroyWindow(hwnd); g_status.close(); return; }

    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 2;
    scd.BufferDesc.Width = 160;
    scd.BufferDesc.Height = 120;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator = 0;
    scd.BufferDesc.RefreshRate.Denominator = 0;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1;
    scd.SampleDesc.Quality = 0;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ComPtr<IDXGISwapChain> swap;
    hr = factory->CreateSwapChain(device.Get(), &scd, &swap);
    if(FAILED(hr)) { std::string e = "CreateSwapChain failed hr=0x" + std::to_string((unsigned long)hr); Log(e.c_str()); DestroyWindow(hwnd); g_status.close(); return; }
    Log("swapchain created");

    ComPtr<ID3D11Texture2D> bb;
    if(FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&bb)))) { Log("GetBuffer failed"); DestroyWindow(hwnd); g_status.close(); return; }
    ComPtr<ID3D11RenderTargetView> bbv;
    device->CreateRenderTargetView(bb.Get(), nullptr, &bbv);

    // staging read-back of the backbuffer
    D3D11_TEXTURE2D_DESC sd{};
    bb->GetDesc(&sd);
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st;
    if(FAILED(device->CreateTexture2D(&sd, nullptr, &st))) { Log("staging failed"); DestroyWindow(hwnd); g_status.close(); return; }

    float clearColor[4] = {0.20f, 0.50f, 0.80f, 1.0f};   // R,G,B floats; B8G8R8A8 memory = B,G,R,A
    context->OMSetRenderTargets(1, bbv.GetAddressOf(), nullptr);
    context->ClearRenderTargetView(bbv.Get(), clearColor);
    context->CopyResource(st.Get(), bb.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    int b0 = 0, g0 = 0, r0 = 0, a0 = 0;
    if(SUCCEEDED(context->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        const unsigned char* p = (const unsigned char*)mapped.pData + (size_t)10 * mapped.RowPitch + 10 * 4;
        b0 = p[0]; g0 = p[1]; r0 = p[2]; a0 = p[3];
        context->Unmap(st.Get(), 0);
    }

    int presentOk = 0;
    for(int i = 0; i < 3; ++i) {
        HRESULT ph = swap->Present(0, 0);
        MSG msg;
        while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if(SUCCEEDED(ph)) ++presentOk;
    }

    // expected memory layout for clear R=51,G=128,B=204 on B8G8R8A8 = [204,128,51,255]
    bool readbackOk = (b0 > 190 && b0 < 215) && (g0 > 115 && g0 < 140) && (r0 > 35 && r0 < 65);
    {
        std::string s = "readback BGRA=" + std::to_string(b0) + "," + std::to_string(g0) + "," + std::to_string(r0) + "," + std::to_string(a0) +
                        " readbackOK=" + (readbackOk ? "YES" : "NO");
        Log(s.c_str());
    }
    {
        std::string s = std::string("presentsOK=") + std::to_string(presentOk) + std::string("/3 ") + (presentOk == 3 ? "PASS" : "FAIL");
        Log(s.c_str());
    }

    swap.Reset(); bbv.Reset(); bb.Reset();
    DestroyWindow(hwnd);
    Log("swapchain probe end");
    g_status.close();
}

// live-loop quit signal
static bool g_loopQuit = false;
static LRESULT CALLBACK LoopWndProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if(m == WM_CLOSE || m == WM_DESTROY ||
       (m == WM_KEYDOWN && w == VK_ESCAPE)) {
        g_loopQuit = true;
        if(m == WM_DESTROY) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

//! Live DX11 render-loop demo on a visible window (Stage 4 render-flip first step).
//! Opens its own window + swapchain, then runs a real present loop (vsync): a
//! coin texture spinning over a time-cycled background. Measures FPS and snapshots
//! one frame to PNG. Auto-runs ~300 frames or until ESC/close. Does NOT touch the
//! live game. Run with --dx11-loop. ASCII comments.
void RunDx11Loop()
{
    g_status.open("loop_probe_status.txt");
    Log("dx11 loop begin");
    g_loopQuit = false;

    const unsigned W = 640, H = 360;
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    static const wchar_t* kClass = L"KiloDx11LoopWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = LoopWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, kClass, L"DX11 Live Loop (ESC to exit)", WS_POPUP,
                                60, 60, W, H, nullptr, nullptr, hInst, nullptr);
    if(hwnd == nullptr) { Log("CreateWindow failed"); g_status.close(); return; }

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    if(FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 3, D3D11_SDK_VERSION, &device, &fl, &context))) {
        Log("D3D11CreateDevice failed"); DestroyWindow(hwnd); g_status.close(); return;
    }

    ComPtr<IDXGIDevice> dxgiDev;      device.As(&dxgiDev);
    ComPtr<IDXGIAdapter> adapter;     dxgiDev->GetAdapter(&adapter);
    ComPtr<IDXGIFactory1> factory;    adapter->GetParent(IID_PPV_ARGS(&factory));

    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 2;
    scd.BufferDesc.Width = W; scd.BufferDesc.Height = H;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator = 0; scd.BufferDesc.RefreshRate.Denominator = 0;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ComPtr<IDXGISwapChain> swap;
    if(FAILED(factory->CreateSwapChain(device.Get(), &scd, &swap))) {
        Log("CreateSwapChain failed"); DestroyWindow(hwnd); g_status.close(); return;
    }
    ShowWindow(hwnd, SW_SHOW); UpdateWindow(hwnd);
    Log("swapchain created + window shown");

    // backbuffer -> RTV
    ComPtr<ID3D11Texture2D> bb;
    swap->GetBuffer(0, IID_PPV_ARGS(&bb));
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(bb.Get(), nullptr, &rtv);
    // snapshot staging
    D3D11_TEXTURE2D_DESC sb{}; bb->GetDesc(&sb);
    sb.Usage = D3D11_USAGE_STAGING; sb.BindFlags = 0; sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> snap;
    device->CreateTexture2D(&sb, nullptr, &snap);

    // coin texture -> srv
    std::vector<unsigned char> alb;
    unsigned aw = 0, ah = 0;
    if(!LoadTextureRGBA(L"data\\Sample\\Coin\\textures\\Coin_Gold_albedo.png", alb, aw, ah)) {
        Log("texture decode failed"); DestroyWindow(hwnd); g_status.close(); return;
    }
    D3D11_TEXTURE2D_DESC td{};
    td.Width = aw; td.Height = ah; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA ti{ alb.data(), aw * 4, 0 };
    ComPtr<ID3D11Texture2D> tex;
    device->CreateTexture2D(&td, &ti, &tex);
    ComPtr<ID3D11ShaderResourceView> srv;
    device->CreateShaderResourceView(tex.Get(), nullptr, &srv);
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    ComPtr<ID3D11SamplerState> ss;
    device->CreateSamplerState(&sd, &ss);

    // coin quad vertex buffer (positions rewritten per frame for CPU rotation)
    struct QV { float x, y, z, u, v; };
    QV quad[6];
    D3D11_BUFFER_DESC qbDesc{}; qbDesc.ByteWidth = sizeof(quad);
    qbDesc.Usage = D3D11_USAGE_DYNAMIC; qbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; qbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    ComPtr<ID3D11Buffer> qb;
    device->CreateBuffer(&qbDesc, nullptr, &qb);

    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    const char* vsCode =
        "struct VI { float3 pos:POSITION; float2 uv:TEXCOORD0; };\n"
        "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
        "VO main(VI i){ VO o; o.pos = float4(i.pos,1.0); o.uv = i.uv; return o; }\n";
    const char* psCode =
        "Texture2D albedo : register(t0);\n"
        "SamplerState sm : register(s0);\n"
        "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; };\n"
        "float4 main(VO i):SV_Target { float3 c = albedo.Sample(sm, i.uv).rgb; return float4(c,1.0); }\n";
    ComPtr<ID3DBlob> vsBlob, psBlob;
    CompileShader(vsCode, "main", "vs_5_0", vsBlob, "loop vs");
    CompileShader(psCode, "main", "ps_5_0", psBlob, "loop ps");
    ComPtr<ID3D11VertexShader> vs;  device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &vs);
    ComPtr<ID3D11InputLayout> layout; device->CreateInputLayout(il, 2, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout);
    ComPtr<ID3D11PixelShader> ps;   device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &ps);

    D3D11_VIEWPORT vp{}; vp.Width = (float)W; vp.Height = (float)H; vp.MaxDepth = 1.0f;
    D3D11_RASTERIZER_DESC rsDesc{}; rsDesc.FillMode = D3D11_FILL_SOLID; rsDesc.CullMode = D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs; device->CreateRasterizerState(&rsDesc, &rs);

    LARGE_INTEGER freq, tPrev, tNow;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&tPrev);
    double fpsMin = 1e9, fpsMax = 0, fpsSum = 0; int fpsCnt = 0;
    bool snapSaved = false;
    const int N = 300;

    for(int frame = 0; frame < N && !g_loopQuit; ++frame) {
        double t = (double)frame / 60.0;
        float ang = (float)t;             // radians over time

        // build a centered, spinning coin quad (half-size 0.45 NDC)
        const float hs = 0.45f;
        float ca = cosf(ang), sa = sinf(ang);
        auto rot = [&](float x, float y) { return std::make_pair(x*ca - y*sa, x*sa + y*ca); };
        // corners in (-1..1) uv-space -> positions
        struct C { float ux, uy, u, v; };
        C c[4] = { {-1,-1,0,1},{ 1,-1,1,1},{ 1, 1,1,0},{ -1, 1,0,0} };
        int idx = 0;
        int tri[6] = {0,1,2, 0,2,3};
        for(int k = 0; k < 6; ++k) {
            C& cc = c[tri[k]];
            auto p = rot(cc.ux * hs, cc.uy * hs);
            quad[idx].x = p.first; quad[idx].y = p.second; quad[idx].z = 0.0f;
            quad[idx].u = cc.u;    quad[idx].v = cc.v;
            ++idx;
        }
        D3D11_MAPPED_SUBRESOURCE wm{};
        if(SUCCEEDED(context->Map(qb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &wm))) {
            memcpy(wm.pData, quad, sizeof(quad));
            context->Unmap(qb.Get(), 0);
        }

        float bg[4] = {
            0.5f + 0.4f * (float)sin(t * 1.3),
            0.5f + 0.4f * (float)sin(t * 1.7 + 2.0f),
            0.5f + 0.4f * (float)sin(t * 1.1 + 4.0f),
            1.0f
        };
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        context->ClearRenderTargetView(rtv.Get(), bg);
        context->RSSetViewports(1, &vp);
        context->RSSetState(rs.Get());
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        UINT stride = (UINT)sizeof(QV), offset = 0;
        context->IASetVertexBuffers(0, 1, qb.GetAddressOf(), &stride, &offset);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->PSSetShader(ps.Get(), nullptr, 0);
        context->PSSetShaderResources(0, 1, srv.GetAddressOf());
        context->PSSetSamplers(0, 1, ss.GetAddressOf());
        context->Draw(6, 0);

        swap->Present(1, 0);

        // pump messages (exit handling)
        MSG msg;
        while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }

        QueryPerformanceCounter(&tNow);
        double dt = (double)(tNow.QuadPart - tPrev.QuadPart) / (double)freq.QuadPart;
        tPrev = tNow;
        if(dt > 0.0) {
            double fps = 1.0 / dt;
            if(fps < fpsMin) fpsMin = fps;
            if(fps > fpsMax) fpsMax = fps;
            fpsSum += fps; ++fpsCnt;
        }

        // snapshot one frame mid-run
        if(!snapSaved && frame == N / 2) {
            context->CopyResource(snap.Get(), bb.Get());
            D3D11_MAPPED_SUBRESOURCE sm{};
            if(SUCCEEDED(context->Map(snap.Get(), 0, D3D11_MAP_READ, 0, &sm))) {
                // backbuffer is B8G8R8A8; convert to RGBA for the PNG writer
                std::vector<unsigned char> rgba((size_t)W * H * 4);
                const unsigned char* src = (const unsigned char*)sm.pData;
                for(unsigned y = 0; y < H; ++y) {
                    const unsigned char* srow = src + (size_t)y * sm.RowPitch;
                    unsigned char* drow = rgba.data() + (size_t)y * W * 4;
                    for(unsigned x = 0; x < W; ++x) {
                        drow[x*4+0] = srow[x*4+2];   // R
                        drow[x*4+1] = srow[x*4+1];   // G
                        drow[x*4+2] = srow[x*4+0];   // B
                        drow[x*4+3] = 255;
                    }
                }
                context->Unmap(snap.Get(), 0);
                bool ok = WritePngRGBA(L"dx11_loop_snapshot.png", W, H, rgba.data(), W * 4);
                Log(ok ? "snapshot png OK" : "snapshot png failed");
                snapSaved = true;
            }
        }
    }

    double fpsAvg = fpsCnt ? fpsSum / fpsCnt : 0.0;
    {
        std::string s = "frames=" + std::to_string(fpsCnt) +
                        " fpsAvg=" + std::to_string((int)fpsAvg) +
                        " fpsMin=" + std::to_string((int)fpsMin) +
                        " fpsMax=" + std::to_string((int)fpsMax);
        Log(s.c_str());
    }
    Log((std::string("DX11_LIVE ") + (fpsCnt > 60 ? "PASS" : "FAIL")).c_str());

    rtv.Reset(); bb.Reset(); swap.Reset();
    DestroyWindow(hwnd);
    Log("dx11 loop end");
    g_status.close();
}

//! Live DX11 model loop: renders a REAL game FBX model (SmallCrystal.fbx via Assimp)
//! rotating in a visible window with depth + directional light over a cycling
//! background (Stage 4 render-flip: real game asset via DX11 in a live loop).
//! Measures FPS + snapshots one frame. ESC/close or ~300 frames to exit. Game untouched.
//! Run with --dx11-model-loop. ASCII comments.
void RunDx11ModelLoop()
{
    g_status.open("model_loop_status.txt");
    Log("dx11 model loop begin");
    g_loopQuit = false;

    const unsigned W = 640, H = 360;
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    std::vector<Vertex> verts;
    std::vector<uint32_t> indices;
    float box[6];
    const bool meshOk = LoadMesh("data/Game/Models/Object/SmallCrystal.fbx", verts, indices, box);
    if(!meshOk) { Log("no mesh; abort"); g_status.close(); return; }
    {
        std::string s = "verts=" + std::to_string(verts.size()) + " indices=" + std::to_string(indices.size());
        Log(s.c_str());
    }

    static const wchar_t* kClass = L"KiloDx11LoopWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = LoopWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, kClass, L"DX11 Model Loop (ESC to exit)", WS_POPUP,
                                60, 60, W, H, nullptr, nullptr, hInst, nullptr);
    if(hwnd == nullptr) { Log("CreateWindow failed"); g_status.close(); return; }

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    if(FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels, 3, D3D11_SDK_VERSION, &device, &fl, &context))) {
        Log("D3D11CreateDevice failed"); DestroyWindow(hwnd); g_status.close(); return;
    }
    ComPtr<IDXGIDevice> dxgiDev; device.As(&dxgiDev);
    ComPtr<IDXGIAdapter> adapter; dxgiDev->GetAdapter(&adapter);
    ComPtr<IDXGIFactory1> factory; adapter->GetParent(IID_PPV_ARGS(&factory));

    DXGI_SWAP_CHAIN_DESC scd{};
    scd.BufferCount = 2;
    scd.BufferDesc.Width = W; scd.BufferDesc.Height = H;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.BufferDesc.RefreshRate.Numerator = 0; scd.BufferDesc.RefreshRate.Denominator = 0;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd; scd.SampleDesc.Count = 1;
    scd.Windowed = TRUE; scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ComPtr<IDXGISwapChain> swap;
    if(FAILED(factory->CreateSwapChain(device.Get(), &scd, &swap))) {
        Log("CreateSwapChain failed"); DestroyWindow(hwnd); g_status.close(); return;
    }
    ShowWindow(hwnd, SW_SHOW); UpdateWindow(hwnd);
    Log("swapchain + window ready");

    ComPtr<ID3D11Texture2D> bb;  swap->GetBuffer(0, IID_PPV_ARGS(&bb));
    ComPtr<ID3D11RenderTargetView> rtv;
    device->CreateRenderTargetView(bb.Get(), nullptr, &rtv);

    D3D11_TEXTURE2D_DESC sb{}; bb->GetDesc(&sb);
    sb.Usage = D3D11_USAGE_STAGING; sb.BindFlags = 0; sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> snap;
    device->CreateTexture2D(&sb, nullptr, &snap);

    // depth
    D3D11_TEXTURE2D_DESC dp{}; dp.Width = W; dp.Height = H; dp.MipLevels = 1; dp.ArraySize = 1;
    dp.Format = DXGI_FORMAT_D32_FLOAT; dp.SampleDesc.Count = 1;
    dp.Usage = D3D11_USAGE_DEFAULT; dp.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> depth; device->CreateTexture2D(&dp, nullptr, &depth);
    ComPtr<ID3D11DepthStencilView> dsv; device->CreateDepthStencilView(depth.Get(), nullptr, &dsv);

    // fit matrix
    float cx = (box[0]+box[3])*0.5f, cy=(box[1]+box[4])*0.5f, cz=(box[2]+box[5])*0.5f;
    float sx = box[3]-box[0], sy=box[4]-box[1], sz=box[5]-box[2];
    float ext = sx; if(sy>ext) ext=sy; if(sz>ext) ext=sz;
    float sc = (ext>1e-5f) ? (2.0f/ext) : 1.0f;
    XMMATRIX fit = XMMatrixMultiply(XMMatrixTranslation(-cx,-cy,-cz), XMMatrixScaling(sc,sc,sc));
    XMMATRIX view  = XMMatrixLookAtLH(XMVectorSet(0.0f,0.6f,-4.0f,1.0f), XMVectorSet(0.0f,0.0f,0.0f,1.0f), XMVectorSet(0.0f,1.0f,0.0f,0.0f));
    XMMATRIX proj  = XMMatrixPerspectiveFovLH(XMConvertToRadians(40.0f), (float)W/(float)H, 0.1f, 100.0f);

    // static VB / IB
    D3D11_SUBRESOURCE_DATA vbInit{ verts.data(), 0, 0 };
    D3D11_BUFFER_DESC vbDesc{}; vbDesc.ByteWidth=(UINT)(verts.size()*sizeof(Vertex));
    vbDesc.Usage=D3D11_USAGE_DEFAULT; vbDesc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
    ComPtr<ID3D11Buffer> vb; if(FAILED(device->CreateBuffer(&vbDesc,&vbInit,&vb))){Log("vb failed"); DestroyWindow(hwnd); g_status.close(); return;}
    D3D11_SUBRESOURCE_DATA ibInit{ indices.data(), 0, 0 };
    D3D11_BUFFER_DESC ibDesc{}; ibDesc.ByteWidth=(UINT)(indices.size()*sizeof(uint32_t));
    ibDesc.Usage=D3D11_USAGE_DEFAULT; ibDesc.BindFlags=D3D11_BIND_INDEX_BUFFER;
    ComPtr<ID3D11Buffer> ib; if(FAILED(device->CreateBuffer(&ibDesc,&ibInit,&ib))){Log("ib failed"); DestroyWindow(hwnd); g_status.close(); return;}

    D3D11_BUFFER_DESC cbDesc{}; cbDesc.ByteWidth=sizeof(CBData);
    cbDesc.Usage=D3D11_USAGE_DEFAULT; cbDesc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> cbuffer; device->CreateBuffer(&cbDesc, nullptr, &cbuffer);

    const char* vsCode =
        "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
        "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; };\n"
        "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; };\n"
        "VO main(VI i){ VO o; o.pos = mul(float4(i.pos,1.0), mvp); o.nrm = normalize(mul(float4(i.nrm,0.0), model).xyz); return o; }\n";
    const char* psCode =
        "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
        "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0):SV_Target { float3 L = normalize(lightDir.xyz); float d = max(dot(normalize(nrm), L), 0.0); return float4(baseColor.rgb * (0.35 + 0.65 * d), 1.0); }\n";
    ComPtr<ID3DBlob> vsBlob, psBlob;
    if(!CompileShader(vsCode,"main","vs_5_0",vsBlob,"mloop vs")){ DestroyWindow(hwnd); g_status.close(); return;}
    if(!CompileShader(psCode,"main","ps_5_0",psBlob,"mloop ps")){ DestroyWindow(hwnd); g_status.close(); return;}
    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0, D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,   0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    ComPtr<ID3D11VertexShader> vs;  device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr,&vs);
    ComPtr<ID3D11InputLayout> layout; device->CreateInputLayout(il,3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout);
    ComPtr<ID3D11PixelShader> ps;   device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr,&ps);

    D3D11_RASTERIZER_DESC rsDesc{}; rsDesc.FillMode=D3D11_FILL_SOLID; rsDesc.CullMode=D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs; device->CreateRasterizerState(&rsDesc,&rs);
    D3D11_DEPTH_STENCIL_DESC dsDesc{}; dsDesc.DepthEnable=TRUE; dsDesc.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL; dsDesc.DepthFunc=D3D11_COMPARISON_LESS;
    ComPtr<ID3D11DepthStencilState> ds; device->CreateDepthStencilState(&dsDesc,&ds);

    D3D11_VIEWPORT vp{}; vp.Width=(float)W; vp.Height=(float)H; vp.MaxDepth=1.0f;

    // particle system + ImGui overlay (composite draw-layer proof: 3D + FX + UI)
    ParticleSystem psys;
    psys.Initialize(4096);
    ParticleConfig pcfg;
    pcfg.size     = 0.55f;
    pcfg.color    = XMFLOAT3(1.0f, 0.78f, 0.35f);
    pcfg.speedMin = 2.0f;  pcfg.speedMax = 4.0f;
    pcfg.gravity  = XMFLOAT3(0.0f, 3.0f, 0.0f);   // sparks rise, away from the crystal
    // spawn ABOVE and BELOW the crystal so billboards sit against the background
    // (not buried inside the opaque crystal's depth), so they are clearly visible.
    psys.AddEmitter(pcfg, XMFLOAT3(0.0f, 1.8f, 0.0f), 500.0f);
    psys.AddEmitter(pcfg, XMFLOAT3(0.0f, -1.8f, 0.0f), 300.0f);
    XMMATRIX viewProj = view * proj;
    XMFLOAT3 camRight(1.0f, 0.0f, 0.0f), camUp(0.0f, 1.0f, 0.0f);

    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    bool imguiOk = ImGui_ImplDX11_Init(device.Get(), context.Get());
    if(imguiOk) {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2((float)W, (float)H);
    }

    LARGE_INTEGER freq,tPrev,tNow; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&tPrev);
    double fpsMin=1e9,fpsMax=0,fpsSum=0; int fpsCnt=0; bool snapSaved=false;
    const int N=300;

    for(int frame=0; frame<N && !g_loopQuit; ++frame) {
        double t=(double)frame/60.0;
        XMMATRIX model = XMMatrixMultiply(fit, XMMatrixRotationY((float)t));
        XMMATRIX mvp   = model * view * proj;
        CBData cb{};
        XMStoreFloat4x4(&cb.mvp, XMMatrixTranspose(mvp));   // HLSL cbuffer = transposed (mul(v,M))
        XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
        XMStoreFloat4(&cb.lightDir, XMVector3Normalize(XMVectorSet(0.3f,-1.0f,-0.6f,0.0f)));
        cb.baseColor = XMFLOAT4(0.85f,0.72f,0.50f,1.0f);
        context->UpdateSubresource(cbuffer.Get(), 0, nullptr, &cb, 0, 0);

        float bg[4] = {
            0.10f + 0.08f*(float)sin(t*1.3),
            0.12f + 0.08f*(float)sin(t*1.7+2.0f),
            0.15f + 0.10f*(float)sin(t*1.1+4.0f),
            1.0f
        };
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
        context->ClearRenderTargetView(rtv.Get(), bg);
        context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
        context->RSSetViewports(1,&vp);
        context->RSSetState(rs.Get());
        context->OMSetDepthStencilState(ds.Get(), 0);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        UINT stride=(UINT)sizeof(Vertex), offset=0;
        context->IASetVertexBuffers(0,1,vb.GetAddressOf(),&stride,&offset);
        context->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R32_UINT, 0);
        context->VSSetShader(vs.Get(), nullptr,0);
        context->VSSetConstantBuffers(0,1,cbuffer.GetAddressOf());
        context->PSSetShader(ps.Get(), nullptr,0);
        context->PSSetConstantBuffers(0,1,cbuffer.GetAddressOf());
        context->DrawIndexed((UINT)indices.size(), 0, 0);

        // particle layer (own additive blend + no-write depth, same RT)
        psys.Update(1.0f / 60.0f);
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
        psys.Render(device.Get(), context.Get(), viewProj, camRight, camUp);

        // UI text layer on top
        if(imguiOk) {
            ImGui_ImplDX11_NewFrame();
            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            dl->AddText(ImVec2(20.0f, 18.0f), ImColor(255, 255, 0), "DX11 live: model + particles + imgui");
            dl->AddRectFilled(ImVec2(20.0f, 44.0f), ImVec2(120.0f, 60.0f), ImColor(0, 200, 255));
            ImGui::Render();
            ImDrawData* dd = ImGui::GetDrawData();
            context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
            if(dd != nullptr && dd->CmdListsCount > 0) ImGui_ImplDX11_RenderDrawData(dd);
        }

        swap->Present(1,0);

        MSG msg; while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}

        QueryPerformanceCounter(&tNow);
        double dt=(double)(tNow.QuadPart-tPrev.QuadPart)/(double)freq.QuadPart; tPrev=tNow;
        if(dt>0.0){double f=1.0/dt; if(f<fpsMin)fpsMin=f; if(f>fpsMax)fpsMax=f; fpsSum+=f; ++fpsCnt;}

        if(!snapSaved && frame==N/2) {
            context->CopyResource(snap.Get(), bb.Get());
            D3D11_MAPPED_SUBRESOURCE sm{};
            if(SUCCEEDED(context->Map(snap.Get(),0,D3D11_MAP_READ,0,&sm))) {
                std::vector<unsigned char> rgba((size_t)W*H*4);
                const unsigned char* src=(const unsigned char*)sm.pData;
                for(unsigned y=0;y<H;++y){ const unsigned char* sr=src+(size_t)y*sm.RowPitch; unsigned char* dr=rgba.data()+(size_t)y*W*4;
                    for(unsigned x=0;x<W;++x){ dr[x*4+0]=sr[x*4+2]; dr[x*4+1]=sr[x*4+1]; dr[x*4+2]=sr[x*4+0]; dr[x*4+3]=255; } }
                context->Unmap(snap.Get(),0);
                Log(WritePngRGBA(L"dx11_model_loop_snapshot.png", W, H, rgba.data(), W*4) ? "snapshot png OK" : "snapshot png failed");
                snapSaved=true;
            }
        }
    }

    double fpsAvg = fpsCnt ? fpsSum/fpsCnt : 0.0;
    Log((std::string("frames=") + std::to_string(fpsCnt) + " fpsAvg=" + std::to_string((int)fpsAvg) +
         " fpsMin=" + std::to_string((int)fpsMin) + " fpsMax=" + std::to_string((int)fpsMax)).c_str());
    Log((std::string("particlesActive=") + std::to_string((int)psys.ActiveCount())).c_str());
    Log((std::string("DX11_MODEL_LIVE ") + (fpsCnt>60 && snapSaved ? "PASS" : "FAIL")).c_str());

    if(imguiOk) { ImGui_ImplDX11_Shutdown(); ImGui::DestroyContext(); }

    rtv.Reset(); bb.Reset(); swap.Reset();
    DestroyWindow(hwnd);
    Log("dx11 model loop end");
    g_status.close();
}

//! Validate the reusable RendererDX11 core on a hidden window: Init builds the
//! device+swapchain+rt+depth; N Begin/End cycles present without error; and a final
//! known clear is read back from the swapchain to confirm the clear path works.
//! Game untouched. Run with --renderer-probe. ASCII comments.
void RunRendererProbe()
{
    g_status.open("renderer_probe_status.txt");
    Log("renderer probe begin");

    const unsigned W = 320, H = 240;
    static const wchar_t* kClass = L"KiloRendererProbeWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = LoopWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, kClass, L"renderer probe", WS_POPUP,
                                0, 0, W, H, nullptr, nullptr, wc.hInstance, nullptr);
    if(hwnd == nullptr) { Log("CreateWindow failed"); g_status.close(); return; }

    g_loopQuit = false;
    RendererDX11& R = RendererDX11::Get();
    if(!R.Init(hwnd, W, H)) { Log("RendererDX11::Init FAILED"); DestroyWindow(hwnd); g_status.close(); return; }
    Log("RendererDX11 ready");

    int okEnd = 0;
    const int N = 60;
    for(int i = 0; i < N && !g_loopQuit; ++i) {
        float c[4] = { 0.2f, 0.2f, 0.5f, 1.0f };
        R.Begin(c);
        if(SUCCEEDED(R.End())) ++okEnd;
        MSG msg; while(PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    {
        std::string s = "presentsOK=" + std::to_string(okEnd) + "/" + std::to_string(N);
        Log(s.c_str());
    }

    // final known clear, then read it straight back from the swapchain (buffer 0,
    // the same buffer the RTV targets) to prove Begin's clear reaches the backbuffer.
    float clearc[4] = { 0.10f, 0.70f, 0.20f, 1.0f };   // -> ~ (26,179,51)
    R.Begin(clearc);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> bb, st;
    R.Swap()->GetBuffer(0, IID_PPV_ARGS(&bb));
    D3D11_TEXTURE2D_DESC sb{}; bb->GetDesc(&sb);
    sb.Usage = D3D11_USAGE_STAGING; sb.BindFlags = 0; sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    bool readOK = false;
    int r = 0, g = 0, b = 0;
    if(SUCCEEDED(R.Device()->CreateTexture2D(&sb, nullptr, &st))) {
        R.Ctx()->CopyResource(st.Get(), bb.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(SUCCEEDED(R.Ctx()->Map(st.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
            const unsigned char* p = (const unsigned char*)mapped.pData + (size_t)(H / 2) * mapped.RowPitch + (size_t)(W / 2) * 4;
            b = p[0]; g = p[1]; r = p[2];   // B8G8R8A8 memory order
            readOK = true;
            R.Ctx()->Unmap(st.Get(), 0);
        }
    }
    bool clearOK = readOK && (r > 20 && r < 32) && (g > 173 && g < 185) && (b > 45 && b < 57);
    {
        std::string s = "centerBGRA=" + std::to_string(r) + "," + std::to_string(g) + "," + std::to_string(b) + " clearOK=" + (clearOK ? "YES" : "NO");
        Log(s.c_str());
    }

    R.Shutdown();
    DestroyWindow(hwnd);
    Log((std::string("RENDERER_CORE ") + ((okEnd == N && clearOK) ? "PASS" : "FAIL")).c_str());
    Log("renderer probe end");
    g_status.close();
}

//! Robust outlier filter for the game scene: game FBXes carry a handful of
//! skin-helper / origin-marker vertices far from the body. Percentile fit scales
//! on the body but those stray vertices STILL RENDER, scaled up into giant sheets.
//! Here: compute per-axis 0.5%/99.5% percentile box, drop any triangle touching a
//! vertex outside box*margin, compact, recompute AABB. Skips if >50% would go.
static void FilterMeshTriangles(std::vector<Vertex>& verts, std::vector<uint32_t>& idx,
                                float outBox[6], unsigned* removedOut)
{
    *removedOut = 0;
    if(idx.empty() || (idx.size() % 3) != 0 || verts.empty()) return;

    auto pct = [](const std::vector<Vertex>& v, unsigned axis) -> std::pair<float,float> {
        std::vector<float> a(v.size());
        for(size_t k=0;k<v.size();++k) a[k] = axis==0 ? v[k].px : (axis==1 ? v[k].py : v[k].pz);
        std::sort(a.begin(), a.end());
        size_t n = a.size(); size_t lo = n/200; if(lo<1) lo=1; size_t hi = n-1-(n/200);
        return std::make_pair(a[lo], a[hi]);
    };
    std::pair<float,float> bx = pct(verts,0u), by = pct(verts,1u), bz = pct(verts,2u);
    float ex = bx.second-bx.first, ey = by.second-by.first, ez = bz.second-bz.first;
    float marg = 0.2f*( (ex>ey? (ex>ez?ex:ez) : (ey>ez?ey:ez)) ) + 1e-4f;
    float lo0=bx.first-marg, hi0=bx.second+marg, lo1=by.first-marg, hi1=by.second+marg, lo2=bz.first-marg, hi2=bz.second+marg;

    std::vector<char> bad(verts.size(), 0);
    for(size_t v = 0; v < verts.size(); ++v) {
        const Vertex& p = verts[v];
        if(p.px<lo0||p.px>hi0||p.py<lo1||p.py>hi1||p.pz<lo2||p.pz>hi2) bad[v]=1;
    }
    std::vector<uint32_t> keepIdx; keepIdx.reserve(idx.size());
    unsigned rem = 0;
    for(size_t t = 0; t < idx.size()/3; ++t) {
        uint32_t a=idx[t*3+0], b=idx[t*3+1], c=idx[t*3+2];
        if(bad[a]||bad[b]||bad[c]) { ++rem; }
        else { keepIdx.push_back(a); keepIdx.push_back(b); keepIdx.push_back(c); }
    }
    if(rem == 0 || keepIdx.size() < idx.size()/2) return;   // too aggressive; keep original

    std::vector<uint32_t> map(verts.size(), 0xFFFFFFFFu);
    std::vector<Vertex>   keepV; keepV.reserve(verts.size());
    for(size_t i = 0; i < keepIdx.size(); ++i) {
        uint32_t v = keepIdx[i];
        if(map[v] == 0xFFFFFFFFu) { map[v] = (uint32_t)keepV.size(); keepV.push_back(verts[v]); }
        keepIdx[i] = map[v];
    }
    verts = std::move(keepV);
    idx   = std::move(keepIdx);

    float mn[3] = {1e9f,1e9f,1e9f}, mx[3] = {-1e9f,-1e9f,-1e9f};
    for(const Vertex& v : verts) {
        mn[0]=std::min(mn[0],v.px); mx[0]=std::max(mx[0],v.px);
        mn[1]=std::min(mn[1],v.py); mx[1]=std::max(mx[1],v.py);
        mn[2]=std::min(mn[2],v.pz); mx[2]=std::max(mx[2],v.pz);
    }
    outBox[0]=mn[0]; outBox[1]=mn[1]; outBox[2]=mn[2];
    outBox[3]=mx[0]; outBox[4]=mx[1]; outBox[5]=mx[2];
    *removedOut = rem;
}

//! First game-integration increment (--dx11-game): boot the reusable RendererDX11
//! core on a visible window and render REAL game assets through it - three real
//! game FBX models (Player1 / Enemy / Crystal), effects via the Effekseer seam
//! (ParticleManager::Load/Play/SetPos), and an ImGui overlay - in a live loop.
//! Proves the target stack (RendererDX11 + Model render + ParticleManager + ImGui)
//! drives actual game content. Game code untouched. ASCII comments.
void RunDx11GameScene()
{
    g_status.open("game_scene_status.txt");
    Log("dx11 game scene begin");
    g_loopQuit = false;

    const unsigned W = 960, H = 600;
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    // ---- load three real game models ----
    struct GameModel {
        const char*            path;
        std::vector<Vertex>    verts;
        std::vector<uint32_t>  indices;
        ComPtr<ID3D11Buffer>   vb, ib;
        XMMATRIX               fit;   // center+scale into ~1.6 units
        XMFLOAT3               pos;
        XMFLOAT3               fspan; // post-fit box full span (for debug projection)
        XMFLOAT4               baseColor;
        unsigned               gid = 0; // GameRender seam handle
    };
    GameModel models[3];
    // Static game props (Player1/Enemy are SKINNED fbx - rest-pose sheets in raw
    // bind space; their correct path is the skin pipeline, validated by --dx11-skin-probe)
    models[0].path = "data/Game/Models/Items/WoodenCrate.fbx";
    models[0].pos  = XMFLOAT3(-2.8f, 0.0f, 0.0f);
    models[0].baseColor = XMFLOAT4(0.55f, 0.38f, 0.22f, 1.0f);   // crate brown
    models[1].path = "data/Game/Models/Object/SmallCrystal.fbx";
    models[1].pos  = XMFLOAT3(2.8f, 0.0f, 0.0f);
    models[1].baseColor = XMFLOAT4(0.30f, 0.80f, 0.90f, 1.0f);   // crystal cyan
    models[2].path = "data/Game/Models/Items/HaloOuter.fbx";
    models[2].pos  = XMFLOAT3(0.0f, 1.2f, -2.0f);
    models[2].baseColor = XMFLOAT4(0.90f, 0.75f, 0.30f, 1.0f);   // halo gold

    int loadedModels = 0;
    for(int i = 0; i < 3; ++i) {
        float box[6];
        if(!LoadMesh(models[i].path, models[i].verts, models[i].indices, box)) {
            std::string s = std::string("model load FAILED: ") + models[i].path;
            Log(s.c_str());
            continue;
        }
        unsigned removed = 0;
        FilterMeshTriangles(models[i].verts, models[i].indices, box, &removed);
        // percentile bounds (0.5%/99.5%): robust to skin-helper vertices that
        // stretch far from the visible body, so fit centers/scales on the BODY.
        auto pct = [](const std::vector<Vertex>& v, unsigned axis) -> std::pair<float,float> {
            std::vector<float> a(v.size());
            for(size_t k=0;k<v.size();++k) a[k] = axis==0 ? v[k].px : (axis==1 ? v[k].py : v[k].pz);
            std::sort(a.begin(), a.end());
            size_t n = a.size(); size_t lo = n/200; if(lo<1) lo=1; size_t hi = n-1-(n/200);
            return std::make_pair(a[lo], a[hi]);
        };
        std::pair<float,float> bx = pct(models[i].verts,0u);
        std::pair<float,float> by = pct(models[i].verts,1u);
        std::pair<float,float> bz = pct(models[i].verts,2u);
        float cx = (bx.first+bx.second)*0.5f, cz=(bz.first+bz.second)*0.5f;
        float sx = bx.second-bx.first, sy=by.second-by.first, sz=bz.second-bz.first;
        float ext = sx; if(sy>ext) ext=sy; if(sz>ext) ext=sz;
        float sc = (ext>1e-5f) ? (1.6f/ext) : 1.0f;
        models[i].fit = XMMatrixMultiply(XMMatrixTranslation(-cx, -by.first, -cz), XMMatrixScaling(sc,sc,sc));
        models[i].fspan = XMFLOAT3(sx*sc, sy*sc, sz*sc);
        std::string s = std::string("model OK tris=") + std::to_string(models[i].indices.size()/3) +
                        " removed=" + std::to_string(removed) +
                        " ext=" + std::to_string((int)(box[3]-box[0])) +
                        " pext=" + std::to_string((int)(ext*100));
        Log(s.c_str());
        ++loadedModels;
    }
    if(loadedModels == 0) { Log("no models; abort"); g_status.close(); return; }

    // ---- window ----
    static const wchar_t* kClass = L"KiloDx11LoopWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = LoopWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, kClass, L"DX11 GAME (Player/Enemy/Crystal + FX)  ESC=quit", WS_POPUP,
                                40, 40, W, H, nullptr, nullptr, hInst, nullptr);
    if(hwnd == nullptr) { Log("CreateWindow failed"); g_status.close(); return; }

    // ---- reusable render core ----
    RendererDX11& R = RendererDX11::Get();
    if(!R.Init(hwnd, W, H)) { Log("RendererDX11::Init FAILED"); DestroyWindow(hwnd); g_status.close(); return; }
    ID3D11Device*  device  = R.Device();
    ID3D11DeviceContext* context = R.Ctx();
    Log("RendererDX11 ready");

    // Stage4 seam: GameRender owns shader/state/transposed cbuffer updates.
    GameRender& GR = GameRender::Get();
    if(GR.Init(device, context)) {
        for(int i = 0; i < 3; ++i) {
            if(models[i].verts.empty()) continue;
            models[i].gid = GR.LoadMesh(models[i].path);
            Log((std::string("GameRender mesh ") + std::to_string(i) +
                 " handle=" + std::to_string(models[i].gid) +
                 (models[i].gid == 0 ? (" err=" + GameRender::LastLoadError()) : "")).c_str());
        }
    } else {
        Log("GameRender init FAILED (fallback to probe draw)");
    }

    // Stage4 step3: skinned Player1 through the reusable skin layer
    // (SkinnedMesh + AnimationController + SkinnedRenderer).
    SkinnedMesh playerMesh;
    unsigned skinHandle = 0;
    AnimationController playerAnim;
    if(playerMesh.Load("data/Game/Models/Player/Player1.fbx")) {
        SkinnedRenderer& SK = SkinnedRenderer::Get();
        if(SK.Init(device, context)) skinHandle = SK.LoadMesh(&playerMesh);
        playerAnim.SetMesh(&playerMesh);
        playerAnim.SetSpeed(0.35f);
        playerAnim.Play();
        Log((std::string("skinned Player1 handle=") + std::to_string(skinHandle) +
             " verts=" + std::to_string(playerMesh.VertexCount()) +
             " bones=" + std::to_string(playerMesh.BoneCount()) +
             " clips=" + std::to_string(playerMesh.NumClips())).c_str());
    } else {
        Log((std::string("skinned Player1 load FAILED: ") + SkinnedMesh::LastError()).c_str());
    }

    // staging texture for the mid-run snapshot
    ComPtr<ID3D11Texture2D> bb, snap;
    R.Swap()->GetBuffer(0, IID_PPV_ARGS(&bb));
    D3D11_TEXTURE2D_DESC sb{}; bb->GetDesc(&sb);
    sb.Usage = D3D11_USAGE_STAGING; sb.BindFlags = 0; sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    device->CreateTexture2D(&sb, nullptr, &snap);

    // ---- per-model GPU buffers ----
    for(int i = 0; i < 3; ++i) {
        if(models[i].verts.empty()) continue;
        D3D11_SUBRESOURCE_DATA vbInit{ models[i].verts.data(), 0, 0 };
        D3D11_BUFFER_DESC vbDesc{}; vbDesc.ByteWidth=(UINT)(models[i].verts.size()*sizeof(Vertex));
        vbDesc.Usage=D3D11_USAGE_DEFAULT; vbDesc.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        if(FAILED(device->CreateBuffer(&vbDesc,&vbInit,&models[i].vb))) { Log("vb failed"); }
        D3D11_SUBRESOURCE_DATA ibInit{ models[i].indices.data(), 0, 0 };
        D3D11_BUFFER_DESC ibDesc{}; ibDesc.ByteWidth=(UINT)(models[i].indices.size()*sizeof(uint32_t));
        ibDesc.Usage=D3D11_USAGE_DEFAULT; ibDesc.BindFlags=D3D11_BIND_INDEX_BUFFER;
        if(FAILED(device->CreateBuffer(&ibDesc,&ibInit,&models[i].ib))) { Log("ib failed"); }
    }

    D3D11_BUFFER_DESC cbDesc{}; cbDesc.ByteWidth=sizeof(CBData);
    cbDesc.Usage=D3D11_USAGE_DYNAMIC; cbDesc.BindFlags=D3D11_BIND_CONSTANT_BUFFER; cbDesc.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
    ComPtr<ID3D11Buffer> cbuffer; device->CreateBuffer(&cbDesc, nullptr, &cbuffer);

    const char* vsCode =
        "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
        "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; };\n"
        "struct VO { float4 pos:SV_Position; float3 nrm:TEXCOORD0; float3 wpos:TEXCOORD1; };\n"
        "VO main(VI i){ VO o; o.pos = mul(float4(i.pos,1.0), mvp); float4 wp = mul(float4(i.pos,1.0), model); o.wpos = wp.xyz; o.nrm = normalize(mul(float4(i.nrm,0.0), model).xyz); return o; }\n";
    const char* psCode =
        "cbuffer CB : register(b0) { float4x4 mvp; float4x4 model; float4 lightDir; float4 baseColor; };\n"
        "float4 main(float4 pos:SV_Position, float3 nrm:TEXCOORD0, float3 wpos:TEXCOORD1):SV_Target {\n"
        "  float3 L = normalize(lightDir.xyz);\n"
        "  float3 N = normalize(nrm);\n"
        "  float d = max(dot(N, L), 0.0);\n"
        "  float3 eye = normalize(float3(0.0,0.6,-1.0) - wpos);\n"
        "  float rim = pow(1.0 - max(dot(N, eye), 0.0), 3.0);\n"
        "  float3 c = baseColor.rgb * (0.32 + 0.60 * d) + rim * 0.25;\n"
        "  return float4(c, 1.0);\n"
        "}\n";
    ComPtr<ID3DBlob> vsBlob, psBlob;
    if(!CompileShader(vsCode,"main","vs_5_0",vsBlob,"game vs")){ R.Shutdown(); DestroyWindow(hwnd); g_status.close(); return;}
    if(!CompileShader(psCode,"main","ps_5_0",psBlob,"game ps")){ R.Shutdown(); DestroyWindow(hwnd); g_status.close(); return;}
    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0, D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,   0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    ComPtr<ID3D11VertexShader> vs;  device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr,&vs);
    ComPtr<ID3D11InputLayout> layout; device->CreateInputLayout(il,3, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &layout);
    ComPtr<ID3D11PixelShader> ps;   device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr,&ps);

    D3D11_RASTERIZER_DESC rsDesc{}; rsDesc.FillMode=D3D11_FILL_SOLID; rsDesc.CullMode=D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs; device->CreateRasterizerState(&rsDesc,&rs);
    D3D11_DEPTH_STENCIL_DESC dsDesc{}; dsDesc.DepthEnable=TRUE; dsDesc.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL; dsDesc.DepthFunc=D3D11_COMPARISON_LESS;
    ComPtr<ID3D11DepthStencilState> ds; device->CreateDepthStencilState(&dsDesc,&ds);

    ShowWindow(hwnd, SW_SHOW); UpdateWindow(hwnd);

    // ---- camera ----
    XMMATRIX view  = XMMatrixLookAtLH(XMVectorSet(0.0f,2.6f,-7.2f,1.0f), XMVectorSet(0.0f,0.7f,0.0f,1.0f), XMVectorSet(0.0f,1.0f,0.0f,0.0f));
    XMMATRIX proj  = XMMatrixPerspectiveFovLH(XMConvertToRadians(42.0f), (float)W/(float)H, 0.1f, 100.0f);
XMMATRIX viewProj = view * proj;
    XMFLOAT3 camRight(1.0f, 0.0f, 0.0f), camUp(0.0f, 1.0f, 0.0f);

    // ---- effects through the real Effekseer seam (ParticleManager) ----
    ParticleManager& PM = ParticleManager::Get();
    PM.Enable(device);
    int hHanabi = PM.Load("data/Game/Models/Effect/hanabi.efkefc");
    int hHit    = PM.Load("data/Game/Models/Effect/hit.efkefc");
    int orbit   = PM.Play(hHanabi, 0.0, 1.4, 0.0, 0.40f);
    PM.SetSpeed(orbit, 0.12f);   // gentle garnish, not a wall of glow
    int hitInst = PM.Play(hHit,    2.8, 0.8, 0.0, 0.50f);
    PM.SetSpeed(hitInst, 0.25f);
    Log((std::string("seam loaded hanabi=") + std::to_string(hHanabi) + " hit=" + std::to_string(hHit)).c_str());

    // ---- ImGui overlay ----
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    bool imguiOk = ImGui_ImplDX11_Init(device, context);
    if(imguiOk) {
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2((float)W, (float)H);
    }

    // ---- per-model isolation capture: each model ALONE -> game_diag_modelN.png ----
    {
        float bgc[4] = { 0.1f, 0.1f, 0.12f, 1.0f };
        for(int i = 0; i < 3; ++i) {
            if(!models[i].vb) continue;
            R.Begin(bgc);
            context->RSSetState(rs.Get());
            context->OMSetDepthStencilState(ds.Get(), 0);
            context->IASetInputLayout(layout.Get());
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(vs.Get(), nullptr,0);
            context->VSSetConstantBuffers(0,1,cbuffer.GetAddressOf());
            context->PSSetShader(ps.Get(), nullptr,0);
            context->PSSetConstantBuffers(0,1,cbuffer.GetAddressOf());
             XMMATRIX model = XMMatrixMultiply(models[i].fit, XMMatrixTranslation(models[i].pos.x, models[i].pos.y, models[i].pos.z));
             XMMATRIX mvp   = model * view * proj;
             CBData cb{};
              // CRITICAL FIX: DirectXMath row-vector matrices must be stored transposed
              // in HLSL cbuffer; probe proved GPU reads memory as column-major (M^T),
              // so mul(v, mvp) applied v * M^T without the transpose.
              XMStoreFloat4x4(&cb.mvp, XMMatrixTranspose(mvp));
              XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
              XMStoreFloat4(&cb.lightDir, XMVector3Normalize(XMVectorSet(0.35f,-1.0f,-0.4f,0.0f)));
              cb.baseColor = models[i].baseColor;
            D3D11_MAPPED_SUBRESOURCE mp{};
            if(SUCCEEDED(context->Map(cbuffer.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mp))) {
                memcpy(mp.pData, &cb, sizeof(CBData));
                context->Unmap(cbuffer.Get(), 0);
            } else { Log("DBG cbuffer Map FAILED (diag)"); }
            UINT stride=(UINT)sizeof(Vertex), offset=0;
            context->IASetVertexBuffers(0,1,models[i].vb.GetAddressOf(),&stride,&offset);
            context->IASetIndexBuffer(models[i].ib.Get(), DXGI_FORMAT_R32_UINT, 0);
            context->DrawIndexed((UINT)models[i].indices.size(), 0, 0);
            context->CopyResource(snap.Get(), bb.Get());
            D3D11_MAPPED_SUBRESOURCE sm{};
            if(SUCCEEDED(context->Map(snap.Get(),0,D3D11_MAP_READ,0,&sm))) {
                std::vector<unsigned char> rgba((size_t)W*H*4);
                const unsigned char* srcp=(const unsigned char*)sm.pData;
                for(unsigned y=0;y<H;++y){ const unsigned char* sr=srcp+(size_t)y*sm.RowPitch; unsigned char* dr=rgba.data()+(size_t)y*W*4;
                    for(unsigned x=0;x<W;++x){ dr[x*4+0]=sr[x*4+2]; dr[x*4+1]=sr[x*4+1]; dr[x*4+2]=sr[x*4+0]; dr[x*4+3]=255; } }
                context->Unmap(snap.Get(),0);
                wchar_t fn[64]; wsprintfW(fn, L"game_diag_r3_%d.png", i);
                std::string s = "diag png model" + std::to_string(i) + " " + (WritePngRGBA(fn, W, H, rgba.data(), W*4) ? "OK" : "FAIL");
                Log(s.c_str());
            }
        }
    }

    LARGE_INTEGER freq,tPrev,tNow; QueryPerformanceFrequency(&freq); QueryPerformanceCounter(&tPrev);
    double fpsMin=1e9,fpsMax=0,fpsSum=0; int fpsCnt=0; bool snapSaved=false;
    double elapsed=0.0;
    const int N=100000;   // time-capped below so the window is watchable (~30s), ESC quits anytime
    ID3D11RenderTargetView* rtvs[1] = { R.Rtv() };

    // ---- Stage4 step2: data-driven scene (per-object Position/Rotation/Scale) ----
    // One entry per drawn object. Objects 0..2 mirror the previous fixed draw
    // order; the last entry is a SECOND INSTANCE of the crystal mesh handle
    // with its own transform (half scale, 90deg offset, drift+pulse), proving
    // multi-instance of one mesh + per-object transform independence.
    std::vector<GameSceneObject> scene;
    for(int i = 0; i < 3; ++i) {
        if(models[i].gid == 0) continue;
        GameSceneObject so;
        so.meshHandle = models[i].gid;
        so.fit        = models[i].fit;
        so.color      = models[i].baseColor;
        so.transform.position = models[i].pos;
        scene.push_back(so);
    }
    if(models[1].gid != 0) {
        GameSceneObject so;
        so.meshHandle = models[1].gid;                        // SAME mesh handle as the cyan crystal
        so.fit        = models[1].fit;
        so.color      = XMFLOAT4(0.30f, 0.90f, 0.45f, 1.0f);  // green-tinted twin
        so.transform.position = XMFLOAT3(0.0f, 0.0f, 3.2f);   // far center row
        so.transform.rotation = XMFLOAT3(0.0f, 90.0f, 0.0f);  // quarter turn offset
        so.transform.scale    = XMFLOAT3(0.5f, 0.5f, 0.5f);   // half size
        scene.push_back(so);
    }
    if(skinHandle != 0) {   // skinned player entry (Stage4 step3)
        GameSceneObject so;
        so.kind       = EObjectKind::Skinned;
        so.skinHandle = skinHandle;
        so.anim       = &playerAnim;
        so.color      = XMFLOAT4(0.75f, 0.78f, 0.72f, 1.0f);   // light bone-white
        so.transform.position = XMFLOAT3(0.0f, 0.05f, -1.1f);
        so.transform.rotation = XMFLOAT3(0.0f, 35.0f, 0.0f);
        scene.push_back(so);
    }
    Log((std::string("scene objects=") + std::to_string(scene.size())).c_str());

    auto LogScene = [&](const char* tag) {
        XMMATRIX vp = view * proj;
        for(size_t i = 0; i < scene.size(); ++i) {
            XMFLOAT3 p = scene[i].WorldPosition();
            XMVECTOR c = XMVector3Transform(XMVectorSet(p.x,p.y,p.z,1.0f), vp);
            float w = XMVectorGetW(c);
            float sxp = -1.0f, syp = -1.0f;
            if(w > 0.01f) { sxp = (XMVectorGetX(c)/w*0.5f+0.5f)*W; syp = (XMVectorGetY(c)/w*0.5f+0.5f)*H; }
            char buf[192];
            std::snprintf(buf, sizeof(buf), "%s obj%u wpos=[%.2f,%.2f,%.2f] rotY=%.0f scale=%.2f screen=[%.0f,%.0f]",
                tag, (unsigned)i, p.x, p.y, p.z, scene[i].transform.rotation.y,
                scene[i].transform.scale.x, sxp, syp);
            Log(buf);
        }
    };

    auto SaveSnapshot = [&](const wchar_t* name) -> bool {
        context->CopyResource(snap.Get(), bb.Get());
        D3D11_MAPPED_SUBRESOURCE sm{};
        if(FAILED(context->Map(snap.Get(),0,D3D11_MAP_READ,0,&sm))) return false;
        std::vector<unsigned char> rgba((size_t)W*H*4);
        const unsigned char* srcp=(const unsigned char*)sm.pData;
        for(unsigned y=0;y<H;++y){ const unsigned char* sr=srcp+(size_t)y*sm.RowPitch; unsigned char* dr=rgba.data()+(size_t)y*W*4;
            for(unsigned x=0;x<W;++x){ dr[x*4+0]=sr[x*4+2]; dr[x*4+1]=sr[x*4+1]; dr[x*4+2]=sr[x*4+0]; dr[x*4+3]=255; } }
        context->Unmap(snap.Get(),0);
        return WritePngRGBA(name, W, H, rgba.data(), W*4);
    };

    for(int frame=0; frame<N && !g_loopQuit && elapsed < 30.0; ++frame) {
        double t=(double)frame/60.0;

        // ---- diagnostic: screen-projected AABB of each model at frame 0 ----
        if(frame == 0) {
            XMMATRIX vp = view * proj;
            for(int i = 0; i < 3; ++i) {
                if(!models[i].vb) continue;
                float minx=1e9f,maxx=-1e9f,miny=1e9f,maxy=-1e9f;
                for(int k = 0; k < 8; ++k) {
                    XMFLOAT3 p(
                        models[i].pos.x + ((k&1) ? 0.5f*models[i].fspan.x : -0.5f*models[i].fspan.x),
                        models[i].pos.y + (k&2)  ? models[i].fspan.y : 0.0f,
                        models[i].pos.z + ((k&4) ? 0.5f*models[i].fspan.z : -0.5f*models[i].fspan.z));
                    XMVECTOR c = XMVector3Transform(XMVectorSet(p.x,p.y,p.z,1.0f), vp);
                    float w = XMVectorGetW(c); if(!(w>0.01f)) continue;
                    float sxp = (XMVectorGetX(c)/w*0.5f+0.5f)*W;
                    float syp = (XMVectorGetY(c)/w*0.5f+0.5f)*H;
                    if(sxp<minx)minx=sxp; if(sxp>maxx)maxx=sxp;
                    if(syp<miny)miny=syp; if(syp>maxy)maxy=syp;
                }
                std::string s = "screenAABB model"+std::to_string(i)+" x=["+std::to_string((int)minx)+","+std::to_string((int)maxx)+
                                "] y=["+std::to_string((int)miny)+","+std::to_string((int)maxy)+"]";
                Log(s.c_str());
            }
            LogScene("t0");
        }

        float bg[4] = {
            0.06f + 0.05f*(float)sin(t*0.9),
            0.08f + 0.05f*(float)sin(t*1.3+2.0f),
            0.12f + 0.06f*(float)sin(t*0.7+4.0f),
            1.0f
        };
        R.Begin(bg);
        context->RSSetState(rs.Get());
        context->OMSetDepthStencilState(ds.Get(), 0);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(), nullptr,0);
        context->VSSetConstantBuffers(0,1,cbuffer.GetAddressOf());
        context->PSSetShader(ps.Get(), nullptr,0);
        context->PSSetConstantBuffers(0,1,cbuffer.GetAddressOf());

        // Scene objects via GameRender seam: per-object transforms (rotating;
        // the crystal twin drifts + pulses scale) all come from GameSceneObject.
        // Skinned entries play through their AnimationController bone palette.
        if(!scene.empty()) {
            if(skinHandle != 0) playerAnim.Update(1.0f / 60.0f);
            for(size_t i = 0; i < scene.size(); ++i) {
                if(i == 3) {   // crystal twin: animated transform (drift + spin + pulse)
                    scene[i].transform.position.y = 0.0f + 0.5f * (float)sin(t * 2.0f);
                    scene[i].transform.rotation.y = 90.0f + 25.0f * (float)t;
                    float s = 0.5f + 0.15f * (float)sin(t * 2.5f);
                    scene[i].transform.scale = XMFLOAT3(s, s, s);
                } else {       // static props spin in place (same as before)
                    scene[i].transform.rotation.y = (float)t * (0.6f + 0.15f*(float)i) * 57.29578f;
                }
            }
            GR.DrawScene(scene, view, proj);
        }

        // Fallback: legacy probe-local draw path (only when GameRender is down).
        if(scene.empty()) {
            for(int i = 0; i < 3; ++i) {
                if(!models[i].vb) continue;
                XMMATRIX model = XMMatrixMultiply(models[i].fit,
                                   XMMatrixRotationY((float)t * (0.6f + 0.15f*i)));
                model = XMMatrixMultiply(model, XMMatrixTranslation(models[i].pos.x, models[i].pos.y, models[i].pos.z));
                XMMATRIX mvp   = model * view * proj;
                CBData cb{};
                // Transpose for HLSL cbuffer (see diag note above).
                XMStoreFloat4x4(&cb.mvp, XMMatrixTranspose(mvp));
                XMStoreFloat4x4(&cb.model, XMMatrixTranspose(model));
                XMStoreFloat4(&cb.lightDir, XMVector3Normalize(XMVectorSet(0.35f,-1.0f,-0.4f,0.0f)));
                cb.baseColor = models[i].baseColor;
                D3D11_MAPPED_SUBRESOURCE mp{};
                if(SUCCEEDED(context->Map(cbuffer.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mp))) {
                    memcpy(mp.pData, &cb, sizeof(CBData));
                    context->Unmap(cbuffer.Get(), 0);
                }
                UINT stride=(UINT)sizeof(Vertex), offset=0;
                context->IASetVertexBuffers(0,1,models[i].vb.GetAddressOf(),&stride,&offset);
                context->IASetIndexBuffer(models[i].ib.Get(), DXGI_FORMAT_R32_UINT, 0);
                context->DrawIndexed((UINT)models[i].indices.size(), 0, 0);
            }
        }

        // particle FX layer, driven through the Effekseer seam
        PM.Update(1.0f / 60.0f);
        float a = (float)t * 1.4f;
        PM.SetPos(orbit, 1.6f * (float)std::cos(a), 1.4f + 0.35f * (float)std::sin(a * 2.0f), 1.6f * (float)std::sin(a));
        if((frame % 180) == 170) { PM.Stop(hitInst); hitInst = PM.Play(hHit, 2.8f, 0.8f, 0.0f, 0.5f); PM.SetSpeed(hitInst, 0.25f); }
        PM.Render(device, context, viewProj, camRight, camUp);

        // UI text layer on top
        if(imguiOk) {
            ImGui_ImplDX11_NewFrame();
            ImGui::NewFrame();
            ImDrawList* dl = ImGui::GetBackgroundDrawList();
            dl->AddText(ImVec2(20.0f, 18.0f), ImColor(255, 255, 0), "DX11 GAME: real models + seam FX + imgui");
            dl->AddRectFilled(ImVec2(20.0f, 44.0f), ImVec2(160.0f, 60.0f), ImColor(0, 200, 255));
            ImGui::Render();
            ImDrawData* dd = ImGui::GetDrawData();
            context->OMSetRenderTargets(1, rtvs, nullptr);
            if(dd != nullptr && dd->CmdListsCount > 0) ImGui_ImplDX11_RenderDrawData(dd);
        }

        R.End();

        MSG msg; while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}

        QueryPerformanceCounter(&tNow);
        double dt=(double)(tNow.QuadPart-tPrev.QuadPart)/(double)freq.QuadPart; tPrev=tNow;
        elapsed += dt;
        if(dt>0.0){double f=1.0/dt; if(f<fpsMin)fpsMin=f; if(f>fpsMax)fpsMax=f; fpsSum+=f; ++fpsCnt;}

        if(!snapSaved && frame==360) {
            Log(SaveSnapshot(L"dx11_game_v2_f360.png") ? "snapshot png OK" : "snapshot png failed");
            snapSaved = true;
            LogScene("snap360");
            Log((std::string("anim360 t=") + std::to_string(playerAnim.Time()) +
                 " playing=" + std::to_string((int)playerAnim.IsPlaying()) +
                 " loop=" + std::to_string((int)playerAnim.Loop())).c_str());
        }
        if(frame==900 && snapSaved) {
            Log(SaveSnapshot(L"dx11_game_v2_f900.png") ? "snapshot2 png OK" : "snapshot2 png failed");
            LogScene("snap900");
            Log((std::string("anim900 t=") + std::to_string(playerAnim.Time()) +
                 " playing=" + std::to_string((int)playerAnim.IsPlaying())).c_str());
        }
    }

    double fpsAvg = fpsCnt ? fpsSum/fpsCnt : 0.0;
    Log((std::string("frames=") + std::to_string(fpsCnt) + " fpsAvg=" + std::to_string((int)fpsAvg) +
         " fpsMin=" + std::to_string((int)fpsMin) + " fpsMax=" + std::to_string((int)fpsMax)).c_str());
    bool sceneOk = (scene.size() == 5) && (skinHandle != 0) && (playerAnim.Time() > 0.0);
    Log((std::string("modelsLoaded=") + std::to_string(loadedModels) + "/3 sceneObjects=" + std::to_string(scene.size()) +
         " skinnedHandle=" + std::to_string(skinHandle) +
         " animT=" + std::to_string(playerAnim.Time()) +
         " particlesActive=" + std::to_string((int)PM.ActiveCount())).c_str());
    Log((std::string("DX11_GAME_SCENE ") + ((loadedModels == 3 && sceneOk && fpsCnt > 60 && snapSaved) ? "PASS" : "FAIL")).c_str());

    if(imguiOk) { ImGui_ImplDX11_Shutdown(); ImGui::DestroyContext(); }
    PM.Disable();
    SkinnedRenderer::Get().Shutdown();
    GR.Shutdown();
    R.Shutdown();
    DestroyWindow(hwnd);
    Log("dx11 game scene end");
    g_status.close();
}

//! Minimal isolation render (--dx11-isolate): offscreen-only, per model, shared
//! helpers but ZERO game-scene transform state (no fspan/percentile/wireframe/
//! particles/imgui). One fit, one draw, one PNG per model. Used to bisect whether
//! the ray artifacts live in the asset data or the game-scene render setup.
void RunDx11Isolate()
{
    g_status.open("isolate_status.txt");
    Log("isolate begin");

    const unsigned W = 480, H = 300;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL fl;
    if(FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
                                D3D11_SDK_VERSION, &device, &fl, &context))) {
        Log("device fail"); g_status.close(); return;
    }

    D3D11_TEXTURE2D_DESC td{}; td.Width=W; td.Height=H; td.MipLevels=1; td.ArraySize=1;
    td.Format=DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count=1;
    td.Usage=D3D11_USAGE_DEFAULT; td.BindFlags=D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> rt; device->CreateTexture2D(&td,nullptr,&rt);
    ComPtr<ID3D11RenderTargetView> rtv; device->CreateRenderTargetView(rt.Get(),nullptr,&rtv);

    td.Format=DXGI_FORMAT_D32_FLOAT; td.BindFlags=D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> dep; device->CreateTexture2D(&td,nullptr,&dep);
    ComPtr<ID3D11DepthStencilView> dsv; device->CreateDepthStencilView(dep.Get(),nullptr,&dsv);

    D3D11_TEXTURE2D_DESC sd = td; sd.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BindFlags=0; sd.Usage=D3D11_USAGE_STAGING; sd.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> st; device->CreateTexture2D(&sd,nullptr,&st);

    const char* vsCode =
        "cbuffer CB : register(b0) { float4x4 mvp; };\n"
        "struct VI { float3 pos:POSITION; float3 nrm:NORMAL; float2 uv:TEXCOORD0; };\n"
        "float4 main(VI i):SV_Position { return mul(float4(i.pos,1.0), mvp); }\n";
    const char* psCode = "float4 main():SV_Target { return float4(0.9f, 0.5f, 0.2f, 1.0); }\n";
    ComPtr<ID3DBlob> vsBlob, psBlob;
    if(!CompileShader(vsCode,"main","vs_5_0",vsBlob,"iso vs")){ g_status.close(); return; }
    if(!CompileShader(psCode,"main","ps_5_0",psBlob,"iso ps")){ g_status.close(); return; }
    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0, D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",  0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,   0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
    };
    ComPtr<ID3D11VertexShader> vs;  device->CreateVertexShader(vsBlob->GetBufferPointer(),vsBlob->GetBufferSize(),nullptr,&vs);
    ComPtr<ID3D11InputLayout> layout; device->CreateInputLayout(il,3,vsBlob->GetBufferPointer(),vsBlob->GetBufferSize(),&layout);
    ComPtr<ID3D11PixelShader> ps;   device->CreatePixelShader(psBlob->GetBufferPointer(),psBlob->GetBufferSize(),nullptr,&ps);
    ComPtr<ID3D11Buffer> cbuffer;
    D3D11_BUFFER_DESC cbd{}; cbd.ByteWidth=64; cbd.Usage=D3D11_USAGE_DEFAULT; cbd.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    device->CreateBuffer(&cbd,nullptr,&cbuffer);
    D3D11_RASTERIZER_DESC rsd{}; rsd.FillMode=D3D11_FILL_SOLID; rsd.CullMode=D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> rs; device->CreateRasterizerState(&rsd,&rs);
    D3D11_DEPTH_STENCIL_DESC dsd{}; dsd.DepthEnable=TRUE; dsd.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL; dsd.DepthFunc=D3D11_COMPARISON_LESS;
    ComPtr<ID3D11DepthStencilState> ds; device->CreateDepthStencilState(&dsd,&ds);
    D3D11_VIEWPORT vp{}; vp.Width=(float)W; vp.Height=(float)H; vp.MaxDepth=1.0f;

    const char* paths[3] = {
        "data/Game/Models/Items/WoodenCrate.fbx",
        "data/Game/Models/Object/SmallCrystal.fbx",
        "data/Game/Models/Items/HaloOuter.fbx",
    };
    const wchar_t* outs[3] = { L"iso_crate.png", L"iso_smallcrystal.png", L"iso_halo.png" };

    for(int i = 0; i < 3; ++i) {
        std::vector<Vertex> verts;
        std::vector<uint32_t> indices;
        float box[6];
        if(!LoadMesh(paths[i], verts, indices, box)) { Log("load fail"); continue; }
        float sx=box[3]-box[0], sy=box[4]-box[1], sz=box[5]-box[2];
        float ext=sx; if(sy>ext)ext=sy; if(sz>ext)ext=sz;
        float sc = ext>1e-5f ? (2.0f/ext) : 1.0f;
        float cx=(box[0]+box[3])*0.5f, cy=(box[1]+box[4])*0.5f, cz=(box[2]+box[5])*0.5f;
        std::string s = "iso model"+std::to_string(i)+" tris="+std::to_string(indices.size()/3)+
                        " spanX="+std::to_string(sx)+" spanY="+std::to_string(sy)+
                        " spanZ="+std::to_string(sz)+" cX="+std::to_string(cx)+
                        " cY="+std::to_string(cy)+" cZ="+std::to_string(cz);
        Log(s.c_str());

        // fit centered at origin so camera is symmetric
        XMMATRIX fit = XMMatrixMultiply(XMMatrixTranslation(-cx,-cy,-cz), XMMatrixScaling(sc,sc,sc));
        XMMATRIX view  = XMMatrixLookAtLH(XMVectorSet(0.0f,0.8f,-3.0f,1.0f), XMVectorSet(0.0f,0.8f,0.0f,1.0f), XMVectorSet(0.0f,1.0f,0.0f,0.0f));
        XMMATRIX proj  = XMMatrixPerspectiveFovLH(XMConvertToRadians(45.0f), (float)W/(float)H, 0.05f, 100.0f);
        XMMATRIX mvp = fit * view * proj;
        float cbData[16]; XMStoreFloat4x4((XMFLOAT4X4*)cbData, XMMatrixTranspose(mvp));   // HLSL cbuffer = transposed (mul(v,M))
        context->UpdateSubresource(cbuffer.Get(),0,nullptr,cbData,0,0);

        D3D11_SUBRESOURCE_DATA vi{ verts.data(),0,0 };
        D3D11_BUFFER_DESC vbd{}; vbd.ByteWidth=(UINT)(verts.size()*sizeof(Vertex)); vbd.Usage=D3D11_USAGE_DEFAULT; vbd.BindFlags=D3D11_BIND_VERTEX_BUFFER;
        ComPtr<ID3D11Buffer> vb; if(FAILED(device->CreateBuffer(&vbd,&vi,&vb))){ Log("vb fail"); continue; }
        D3D11_SUBRESOURCE_DATA ii{ indices.data(),0,0 };
        D3D11_BUFFER_DESC ibd{}; ibd.ByteWidth=(UINT)(indices.size()*sizeof(uint32_t)); ibd.Usage=D3D11_USAGE_DEFAULT; ibd.BindFlags=D3D11_BIND_INDEX_BUFFER;
        ComPtr<ID3D11Buffer> ib; if(FAILED(device->CreateBuffer(&ibd,&ii,&ib))){ Log("ib fail"); continue; }

        float clear[4]={0.1f,0.1f,0.13f,1.0f};
        context->OMSetRenderTargets(1,rtv.GetAddressOf(),dsv.Get());
        context->ClearRenderTargetView(rtv.Get(),clear);
        context->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,1.0f,0);
        context->RSSetViewports(1,&vp);
        context->RSSetState(rs.Get());
        context->OMSetDepthStencilState(ds.Get(),0);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        UINT stride=(UINT)sizeof(Vertex), off=0;
        context->IASetVertexBuffers(0,1,vb.GetAddressOf(),&stride,&off);
        context->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
        context->VSSetShader(vs.Get(),nullptr,0); context->VSSetConstantBuffers(0,1,cbuffer.GetAddressOf());
        context->PSSetShader(ps.Get(),nullptr,0);
        context->DrawIndexed((UINT)indices.size(),0,0);

        context->CopyResource(st.Get(),rt.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        if(SUCCEEDED(context->Map(st.Get(),0,D3D11_MAP_READ,0,&m))){
            std::vector<unsigned char> rgba((size_t)W*H*4);
            const unsigned char* sp=(const unsigned char*)m.pData;
            for(unsigned y=0;y<H;++y){ const unsigned char* sr=sp+(size_t)y*m.RowPitch; unsigned char* dr=rgba.data()+(size_t)y*W*4;
                memcpy(dr,sr,W*4); }
            context->Unmap(st.Get(),0);
            static const char* ascii[3] = { "iso_crate.png", "iso_smallcrystal.png", "iso_halo.png" };
            std::string r = std::string("iso png ") + ascii[i] + (WritePngRGBA(outs[i],W,H,rgba.data(),W*4) ? " OK" : " FAIL");
            Log(r.c_str());
        }
    }
    Log("isolate end");
    g_status.close();
}

