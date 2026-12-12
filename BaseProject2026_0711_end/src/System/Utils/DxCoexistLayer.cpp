// ASCII-only.
// Stage4 E0 implementation. See RENDER_MIGRATION_PLAN.md section E0 and the
// header for the ordering rules. All state evidence goes to coexist_status.txt.

#include "System/Utils/DxCoexistLayer.h"

#include "System/Graphics/GameRender.h"
#include "System/Graphics/ParticleManager.h"

#include <cstdio>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

// Minimal PNG writer exported from RenderProbe.cpp (kept single-implementation).
bool WritePngRGBA(const wchar_t* path, unsigned w, unsigned h,
                  const unsigned char* rgba, unsigned srcStride);

using namespace DirectX;

namespace {

const int   kEvidenceFrames = 120;                  // ~1s at 60fps
const float kDt             = 1.0f / 60.0f;
const XMFLOAT4 kCrystalColor(0.30f, 0.80f, 0.90f, 1.0f);   // same cyan as --dx11-game

std::ofstream g_status;

// Borrowed (never owned): DxLib owns device/context/backbuffer until DxLib_End.
ID3D11Device*          g_device = nullptr;
ID3D11DeviceContext*   g_ctx    = nullptr;
ID3D11Texture2D*       g_bb     = nullptr;
unsigned               g_bbW    = 0;
unsigned               g_bbH    = 0;
DXGI_FORMAT            g_bbFmt  = DXGI_FORMAT_UNKNOWN;

ComPtr<ID3D11Texture2D>        g_staging;           // CPU readback of g_bb
ComPtr<ID3D11DepthStencilState> g_ds;               // depth test ON, write OFF

unsigned g_mesh   = 0;   // GameRender handle (SmallCrystal)
int      g_hHanabi = 0;  // ParticleManager effect handle
int      g_orbit   = 0;  // ParticleManager instance handle
bool     g_ready   = false;

int   g_frame = 0;
float g_time  = 0.0f;
float g_dist  = 2.0f;                 // crystal distance in front of the DxLib camera

// Camera taken straight from DxLib (the very matrices MV1 draws consume).
// NOTE (measured on the running title scene): the game renders its 3D through
// scene-owned native constant buffers (b10), leaving the DxLib camera at its
// 2D default (eye ~ (640,360,-623)). So these matrices are logged as evidence
// but the overlay uses its own perspective camera below; co-existence proof
// (same device/context/RTV/DSV, per-frame restore) is unaffected.
XMMATRIX g_view = XMMatrixIdentity();
XMMATRIX g_proj = XMMatrixIdentity();
XMFLOAT4X4 g_viewF;                       // float view for basis extraction
XMFLOAT3 g_eye(0, 0, 0), g_right(1, 0, 0), g_up(0, 1, 0);

// Overlay camera: fixed perspective, crystal spins at screen centre.
XMMATRIX g_ovView, g_ovProj;
XMFLOAT3 g_ovRight(1, 0, 0), g_ovUp(0, 1, 0);

XMFLOAT3 g_crystalPos(0, 0, 0);
XMMATRIX g_fit = XMMatrixIdentity();

void LogLine(const char* text)
{
    if(g_status.is_open()) {
        g_status << text << "\n";
        g_status.flush();
    }
}

// DxLib::MATRIX/XMFLOAT4X4/DirectXMath share one memory layout (VectorMath.h
// raw-casts prove it); row-vector convention: v * view * proj.
void LoadCameraDx()
{
    const DxLib::MATRIX vm = DxLib::GetCameraViewMatrix();
    const DxLib::MATRIX pm = DxLib::GetCameraProjectionMatrix();
    const DxLib::VECTOR  ep = DxLib::GetCameraPosition();
    g_view  = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&vm));
    g_proj  = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&pm));
    XMStoreFloat4x4(&g_viewF, g_view);
    g_eye   = XMFLOAT3(static_cast<float>(ep.x), static_cast<float>(ep.y), static_cast<float>(ep.z));
    g_right = XMFLOAT3(g_viewF.m[0][0], g_viewF.m[0][1], g_viewF.m[0][2]);
    g_up    = XMFLOAT3(g_viewF.m[1][0], g_viewF.m[1][1], g_viewF.m[1][2]);
}

// Evidence: which CB objects are bound right now (raw pointers, no deref).
void LogCb(const char* tag)
{
    if(g_ctx == nullptr) return;
    static const UINT kSlots[4] = { 0, 4, 10, 11 };
    char buf[256];
    int  n = 0;
    n += snprintf(buf + n, sizeof(buf) - n, "%s", tag);
    for(UINT i = 0; i < 4; ++i) {
        ComPtr<ID3D11Buffer> cb;
        g_ctx->PSGetConstantBuffers(kSlots[i], 1, cb.GetAddressOf());
        n += snprintf(buf + n, sizeof(buf) - n, " PSb%u=%012llX", kSlots[i],
                      (unsigned long long)(uintptr_t)cb.Get());
    }
    for(UINT i = 0; i < 3; ++i) {
        static const UINT kVs[3] = { 0, 10, 11 };
        ComPtr<ID3D11Buffer> cb;
        g_ctx->VSGetConstantBuffers(kVs[i], 1, cb.GetAddressOf());
        n += snprintf(buf + n, sizeof(buf) - n, " VSb%u=%012llX", kVs[i],
                      (unsigned long long)(uintptr_t)cb.Get());
    }
    LogLine(buf);
}

// Evidence: read the shared backbuffer at the hook point (before imgui/flip)
// and count cyan-ish (crystal) and overall bright pixels. Optionally save PNG.
void SampleBackbuffer(bool savePng)
{
    if(g_staging == nullptr || g_bb == nullptr) return;
    g_ctx->CopyResource(g_staging.Get(), g_bb);
    D3D11_MAPPED_SUBRESOURCE m{};
    if(FAILED(g_ctx->Map(g_staging.Get(), 0, D3D11_MAP_READ, 0, &m))) {
        LogLine("sample: staging map FAILED");
        return;
    }
    const unsigned char* px = static_cast<const unsigned char*>(m.pData);
    // DxLib backbuffer measured as DXGI_FORMAT_R8G8B8A8_UNORM (28); keep the
    // B8G8R8A8 path too in case the format ever changes (87).
    const bool isBgra = (g_bbFmt == DXGI_FORMAT_B8G8R8A8_UNORM);
    unsigned cyan = 0, bright = 0;
    for(unsigned y = 0; y < g_bbH; ++y) {
        const unsigned char* row = px + (size_t)y * m.RowPitch;
        for(unsigned x = 0; x < g_bbW; ++x) {
            const unsigned char* p = row + (size_t)x * 4;
            unsigned r = isBgra ? p[2] : p[0];
            unsigned g = p[1];
            unsigned b = isBgra ? p[0] : p[2];
            if(r < 170 && g > 140 && b > 150 && g > r + 50 && b > r + 50) ++cyan;
            if(r + g + b > 300) ++bright;
        }
    }
    g_ctx->Unmap(g_staging.Get(), 0);

    char buf[128];
    snprintf(buf, sizeof(buf), "sample f=%d cyan=%u bright=%u", g_frame, cyan, bright);
    LogLine(buf);

    if(cyan == 0 && (g_frame == 240 || g_frame == 360)) {   // visibility fallback
        g_dist *= 0.6f;
        snprintf(buf, sizeof(buf), "fallback: crystal dist -> %.2f (cyan=0)", g_dist);
        LogLine(buf);
    }

    if(savePng) {
        std::vector<unsigned char> rgba((size_t)g_bbW * g_bbH * 4);
        for(unsigned y = 0; y < g_bbH; ++y) {
            const unsigned char* row = px + (size_t)y * m.RowPitch;
            unsigned char* dr = rgba.data() + (size_t)y * g_bbW * 4;
            for(unsigned x = 0; x < g_bbW; ++x) {
                dr[x*4+0] = isBgra ? row[x*4+2] : row[x*4+0];
                dr[x*4+1] = row[x*4+1];
                dr[x*4+2] = isBgra ? row[x*4+0] : row[x*4+2];
                dr[x*4+3] = 255;
            }
        }
        wchar_t name[64];
        wsprintfW(name, L"dx11_coexist_hook_f%d.png", g_frame);
        snprintf(buf, sizeof(buf), "hook png f=%d %s", g_frame,
                  WritePngRGBA(name, g_bbW, g_bbH, rgba.data(), g_bbW * 4) ? "OK" : "FAIL");
        LogLine(buf);
    }
}

void LogFrame()
{
    XMMATRIX vp = g_ovView * g_ovProj;
    XMVECTOR c = XMVector3Transform(XMVectorSet(g_crystalPos.x, g_crystalPos.y, g_crystalPos.z, 1.0f), vp);
    float w = XMVectorGetW(c);
    float sx = (w > 0.01f) ? (XMVectorGetX(c) / w * 0.5f + 0.5f) * g_bbW : -1.0f;
    float sy = (w > 0.01f) ? (XMVectorGetY(c) / w * 0.5f + 0.5f) * g_bbH : -1.0f;
    char buf[256];
    snprintf(buf, sizeof(buf),
             "frame=%d t=%.2f crystalProj=[%.0f,%.0f] active=%d dxlibEye=[%.0f,%.0f,%.0f]",
             g_frame, g_time, sx, sy,
             (int)ParticleManager::Get().ActiveCount(), g_eye.x, g_eye.y, g_eye.z);
    LogLine(buf);
}

} // namespace

bool DxCoexistLayer::Init()
{
    if(g_ready) return true;
    g_status.open("coexist_status.txt", std::ios::out | std::ios::trunc);
    LogLine("coexist init begin (Stage4 E0)");

    g_device = reinterpret_cast<ID3D11Device*>(const_cast<void*>(DxLib::GetUseDirect3D11Device()));
    g_ctx    = reinterpret_cast<ID3D11DeviceContext*>(const_cast<void*>(DxLib::GetUseDirect3D11DeviceContext()));
    g_bb     = static_cast<ID3D11Texture2D*>(const_cast<void*>(DxLib::GetUseDirect3D11BackBufferTexture2D()));
    if(g_device == nullptr || g_ctx == nullptr || g_bb == nullptr) {
        LogLine("FAIL: DxLib DX11 device/context/backbuffer not available");
        g_status.close();
        return false;
    }
    char buf[128];
    snprintf(buf, sizeof(buf), "device=%llX ctx=%llX bb=%llX",
             (unsigned long long)(uintptr_t)g_device, (unsigned long long)(uintptr_t)g_ctx,
             (unsigned long long)(uintptr_t)g_bb);
    LogLine(buf);

    D3D11_TEXTURE2D_DESC bd{};
    g_bb->GetDesc(&bd);
    g_bbW  = bd.Width;
    g_bbH  = bd.Height;
    g_bbFmt = bd.Format;
    snprintf(buf, sizeof(buf), "backbuffer %ux%u fmt=%d (expect B8G8R8A8=87)", g_bbW, g_bbH, (int)g_bbFmt);
    LogLine(buf);

    // Overlay depth: the game never pushes its 3D camera into the DxLib camera
    // state (measured), so scene depth and our projection are separate spaces.
    // Test off + write off: pure additive-on-top overlay, zero depth conflict.
    D3D11_DEPTH_STENCIL_DESC dsd{};
    dsd.DepthEnable    = FALSE;
    dsd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    dsd.DepthFunc      = D3D11_COMPARISON_LESS;
    if(FAILED(g_device->CreateDepthStencilState(&dsd, &g_ds))) {
        LogLine("FAIL: depth state create");
        g_status.close();
        return false;
    }

    // CPU readback of the shared backbuffer.
    D3D11_TEXTURE2D_DESC sd = bd;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    if(FAILED(g_device->CreateTexture2D(&sd, nullptr, &g_staging))) {
        LogLine("FAIL: staging create");
        g_status.close();
        return false;
    }

    if(!GameRender::Get().Init(g_device, g_ctx)) {
        LogLine("FAIL: GameRender init");
        g_status.close();
        return false;
    }
    float box[6];
    g_mesh = GameRender::Get().LoadMesh("data/Game/Models/Object/SmallCrystal.fbx", box);
    if(g_mesh == 0) {
        snprintf(buf, sizeof(buf), "FAIL: crystal mesh load: %s", GameRender::LastLoadError().c_str());
        LogLine(buf);
        g_status.close();
        return false;
    }
    {   // fit into ~1.6 units, same recipe as the game-scene probe
        float mn[3] = { box[0], box[1], box[2] };
        float mx[3] = { box[3], box[4], box[5] };
        float ex = mx[0] - mn[0];
        if(mx[1] - mn[1] > ex) ex = mx[1] - mn[1];
        if(mx[2] - mn[2] > ex) ex = mx[2] - mn[2];
        float sc = (ex > 1e-5f) ? (1.6f / ex) : 1.0f;
        float cx = (mn[0] + mx[0]) * 0.5f, cy = (mn[1] + mx[1]) * 0.5f, cz = (mn[2] + mx[2]) * 0.5f;
        g_fit = XMMatrixMultiply(XMMatrixTranslation(-cx, -cy, -cz), XMMatrixScaling(sc, sc, sc));
    }
    snprintf(buf, sizeof(buf), "crystal mesh handle=%u fit=1.6-unit", g_mesh);
    LogLine(buf);

    // Overlay perspective camera: crystal spins at screen centre, particles orbit it.
    g_ovView = XMMatrixLookAtLH(XMVectorSet(0.0f, 1.15f, -3.0f, 1.0f),
                                XMVectorSet(0.0f, 0.15f, 0.0f, 1.0f),
                                XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f));
    g_ovProj = XMMatrixPerspectiveFovLH(XMConvertToRadians(45.0f),
                                        (float)g_bbW / (float)g_bbH, 0.1f, 100.0f);
    // Axis-aligned (on -z looking +z): camera basis is world +x/+y.
    g_ovRight = XMFLOAT3(1.0f, 0.0f, 0.0f);
    g_ovUp    = XMFLOAT3(0.0f, 1.0f, 0.0f);
    LogLine("overlay cam eye=(0,1.15,-3) fov=45 (own, see header note)");

    // Evidence: what the DxLib camera state actually reads on this scene.
    LoadCameraDx();
    snprintf(buf, sizeof(buf), "DxLib cam read: eye=[%.2f,%.2f,%.2f] view.m22=%.2f (2D default expected)",
             g_eye.x, g_eye.y, g_eye.z, g_viewF.m[2][2]);
    LogLine(buf);

    // Effects through the Effekseer seam (same hanabi as --dx11-game).
    ParticleManager& pm = ParticleManager::Get();
    pm.Enable(g_device);
    g_hHanabi = pm.Load("data/Game/Models/Effect/hanabi.efkefc");
    g_orbit   = pm.Play(g_hHanabi, 0.0, 0.0, 0.0, 0.35f);
    pm.SetSpeed(g_orbit, 0.12f);
    snprintf(buf, sizeof(buf), "hanabi effect=%d instance=%d", g_hHanabi, g_orbit);
    LogLine(buf);

    g_ready = true;
    LogLine("coexist init OK");
    return true;
}

void DxCoexistLayer::Update()
{
    if(!g_ready) return;

    // Crystal spins at the overlay camera's world centre (screen centre).
    g_crystalPos = XMFLOAT3(0.0f, 0.15f + 0.08f * std::sin(g_time * 1.6f), 0.0f);

    float a = g_time * 1.4f;
    ParticleManager& pm = ParticleManager::Get();
    pm.SetPos(g_orbit,
              g_crystalPos.x + 0.90f * std::cos(a),
              g_crystalPos.y + 0.30f * std::sin(a * 2.0f),
              g_crystalPos.z + 0.90f * std::sin(a));
    pm.Update(kDt);

    LoadCameraDx();     // evidence only (logged at LogFrame)
    g_time += kDt;
    ++g_frame;
}

void DxCoexistLayer::Draw()
{
    if(!g_ready) return;

    const bool evidence = ((g_frame % kEvidenceFrames) == 0);
    if(evidence) LogCb("CB-before ");

    // Rule: flush pending DxLib primitives before native binding changes.
    DxLib::RenderVertex();

    // Same views the engine's SetRenderTarget binds (shared backbuffer).
    ID3D11RenderTargetView*   rtv = GetBackBuffer()->rtv();
    ID3D11DepthStencilView*   dsv = GetDepthStencil()->dsv();
    if(rtv == nullptr || dsv == nullptr) return;
    g_ctx->OMSetRenderTargets(1, &rtv, dsv);
    D3D11_VIEWPORT vp{ 0.0f, 0.0f, (FLOAT)g_bbW, (FLOAT)g_bbH, 0.0f, 1.0f };
    g_ctx->RSSetViewports(1, &vp);
    D3D11_RECT sc{ 0, 0, (LONG)g_bbW, (LONG)g_bbH };
    g_ctx->RSSetScissorRects(1, &sc);
    g_ctx->OMSetDepthStencilState(g_ds.Get(), 0);   // test scene depth, no write

    XMMATRIX model = XMMatrixMultiply(
        XMMatrixMultiply(
            XMMatrixMultiply(g_fit, XMMatrixScaling(0.85f, 0.85f, 0.85f)),
            XMMatrixRotationY(g_time * 0.7f)),
        XMMatrixTranslation(g_crystalPos.x, g_crystalPos.y, g_crystalPos.z));
    GameRender::Get().Draw(g_mesh, model, kCrystalColor, g_ovView, g_ovProj);

    // Additive particles (own blend/depth state, no z write) on top.
    ParticleManager::Get().Render(g_device, g_ctx, g_ovView * g_ovProj, g_ovRight, g_ovUp);

    if(evidence) {
        LogCb("CB-after  ");
        SampleBackbuffer((g_frame == 120) || (g_frame == 600));
        LogFrame();
    }

    // Rule: restore DxLib internal state before anything else touches DxLib.
    DxLib::RefreshDxLibDirect3DSetting();
    if(evidence) LogCb("CB-refresh");
}

void DxCoexistLayer::Shutdown()
{
    if(g_status.is_open()) {
        char buf[64];
        snprintf(buf, sizeof(buf), "coexist end frames=%d dist=%.2f", g_frame, g_dist);
        LogLine(buf);
    }
    g_ready = false;
    ParticleManager::Get().Disable();
    GameRender::Get().Shutdown();
    g_staging.Reset();
    g_ds.Reset();
    g_device = nullptr;
    g_ctx    = nullptr;
    g_bb     = nullptr;
    if(g_status.is_open()) g_status.close();
}
