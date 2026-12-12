// ASCII-only.
// Implementation of the reusable ParticleSystem (CPU sim + DX11 instanced billboards).

#include "Particle.h"
#include <cmath>
#include <cstring>
#include <cfloat>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

using DirectX::XMFLOAT3;
using DirectX::XMFLOAT4;
using DirectX::XMFLOAT4X4;
using DirectX::XMMATRIX;
using DirectX::XMVECTOR;

namespace {

struct PBCB {
    XMFLOAT4X4 viewProj;
    XMFLOAT4   camRight;
    XMFLOAT4   camUp;
};

const char* kVsCode =
    "cbuffer CB : register(b0) { float4x4 viewProj; float4 camRight; float4 camUp; };\n"
    "struct VI { float3 corner:POSITION; };\n"
    "struct VI2 { float3 center:TEXCOORD0; float size:TEXCOORD1; float3 color:COLOR0; float alpha:TEXCOORD2; };\n"
    "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; float3 color:COLOR0; float alpha:TEXCOORD1; };\n"
    "VO main(VI v, VI2 i){ VO o; float3 w = i.center + camRight.xyz*(v.corner.x*i.size) + camUp.xyz*(v.corner.y*i.size); o.pos = mul(float4(w,1.0), viewProj); o.uv = v.corner + 0.5; o.color = i.color; o.alpha = i.alpha; return o; }\n";

const char* kPsCode =
    "struct VO { float4 pos:SV_Position; float2 uv:TEXCOORD0; float3 color:COLOR0; float alpha:TEXCOORD1; };\n"
    "float4 main(VO i):SV_Target { float2 d = i.uv - 0.5; float r2 = dot(d,d); float a = saturate(1.0 - r2*4.0); float fa = i.alpha * a; return float4(i.color * fa, fa); }\n";

struct QuadV { float x, y, z; };
const QuadV kQuad[6] = {
    {-0.5f,-0.5f,0}, { 0.5f,-0.5f,0}, { 0.5f, 0.5f,0},
    {-0.5f,-0.5f,0}, { 0.5f, 0.5f,0}, {-0.5f, 0.5f,0},
};

}   // namespace

ParticleSystem::ParticleSystem()
    : m_rng(20260711u)
{
}

ParticleSystem::~ParticleSystem()
{
}

bool ParticleSystem::Initialize(unsigned maxParticles)
{
    if(maxParticles == 0) { return false; }
    m_cfg.maxParticles = (int)maxParticles;
    m_pool.resize(maxParticles);
    return true;
}

void ParticleSystem::SetConfig(const ParticleConfig& cfg)
{
    m_cfg = cfg;
}

void ParticleSystem::SpawnOne(const ParticleConfig& cfg, const XMFLOAT3& origin)
{
    if((int)m_active >= m_cfg.maxParticles) { return; }
    std::uniform_real_distribution<float> dir(-1.0f, 1.0f);
    std::uniform_real_distribution<float> spd(cfg.speedMin, cfg.speedMax);
    std::uniform_real_distribution<float> jit(-cfg.spread, cfg.spread);
    std::uniform_real_distribution<float> lifeD(cfg.lifetimeMin, cfg.lifetimeMax);

    Particle p{};
    p.pos = XMFLOAT3(origin.x + jit(m_rng), origin.y + jit(m_rng), origin.z + jit(m_rng));
    float dx = dir(m_rng), dy = dir(m_rng), dz = dir(m_rng);
    float len = std::sqrtf(dx*dx + dy*dy + dz*dz);
    if(len < 1e-5f) { dx = 0.0f; dy = 1.0f; dz = 0.0f; len = 1.0f; }
    float s = spd(m_rng) / len;
    p.vel = XMFLOAT3(dx*s, dy*s, dz*s);
    p.maxLife = lifeD(m_rng);
    p.life = p.maxLife;
    p.size = cfg.size;
    p.color = cfg.color;
    m_pool[m_active] = p;
    ++m_active;
}

void ParticleSystem::Emit(const XMFLOAT3& origin, int count)
{
    if(count <= 0) { count = m_cfg.burstCount; }
    for(int i = 0; i < count; ++i) { SpawnOne(m_cfg, origin); }
}

int ParticleSystem::AddEmitter(const ParticleConfig& cfg, const XMFLOAT3& pos, float rate)
{
    Emitter e{};
    e.cfg   = cfg;
    e.pos   = pos;
    e.rate  = rate;
    e.acc   = 0.0f;
    e.alive = true;
    e.id    = m_nextEmitterId++;
    m_emitters.push_back(e);

    // e1: a burst spawns immediately at this emitter's position so a one-shot
    // effect is already in the pool even if the emitter is killed shortly after.
    for(int i = 0; i < cfg.initialBurst; ++i) { SpawnOne(cfg, pos); }

    return e.id;
}

void ParticleSystem::SetEmitterPos(int id, const XMFLOAT3& pos)
{
    for(Emitter& e : m_emitters) { if(e.id == id) { e.pos = pos; return; } }
}

void ParticleSystem::SetEmitterRate(int id, float rate)
{
    for(Emitter& e : m_emitters) { if(e.id == id) { e.rate = rate; return; } }
}

void ParticleSystem::KillEmitter(int id)
{
    for(Emitter& e : m_emitters) { if(e.id == id) { e.alive = false; return; } }
}

bool ParticleSystem::EmitterAlive(int id) const
{
    for(const Emitter& e : m_emitters) { if(e.id == id) { return e.alive; } }
    return false;
}

void ParticleSystem::Update(float dt)
{
    if(dt <= 0.0f) { return; }

    // spawn from live emitters
    for(Emitter& e : m_emitters) {
        if(!e.alive) { continue; }
        // e1: bounded-lifetime emitters self-retire after emitDuration.
        if(e.cfg.emitDuration > 0.0f) {
            e.elapsed += dt;
            if(e.elapsed >= e.cfg.emitDuration) { e.alive = false; continue; }
        }
        e.acc += e.rate * dt;
        int n = (int)e.acc;
        if(n > 0) {
            e.acc -= (float)n;
            for(int i = 0; i < n; ++i) { SpawnOne(e.cfg, e.pos); }
        }
    }

    // integrate + expire
    for(size_t i = 0; i < m_active; ) {
        Particle& p = m_pool[i];
        p.vel.x += m_cfg.gravity.x * dt;
        p.vel.y += m_cfg.gravity.y * dt;
        p.vel.z += m_cfg.gravity.z * dt;
        p.pos.x += p.vel.x * dt;
        p.pos.y += p.vel.y * dt;
        p.pos.z += p.vel.z * dt;
        p.life  -= dt;
        if(p.life <= 0.0f) {
            m_pool[i] = m_pool[m_active - 1];
            --m_active;
        } else {
            ++i;
        }
    }
}

void ParticleSystem::Clear()
{
    m_active = 0;
    m_emitters.clear();
}

bool ParticleSystem::EnsureGpu(ID3D11Device* dev)
{
    if(dev == nullptr) { return false; }
    if(m_dev == dev && m_vs.Get() != nullptr && m_vbInst.Get() != nullptr) { return true; }

    m_dev    = dev;
    m_instCap = (unsigned)m_cfg.maxParticles;

    // quad vertex buffer (static)
    D3D11_SUBRESOURCE_DATA qInit{ kQuad, 0, 0 };
    D3D11_BUFFER_DESC qbDesc{}; qbDesc.ByteWidth = sizeof(kQuad);
    qbDesc.Usage = D3D11_USAGE_DEFAULT; qbDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    if(FAILED(dev->CreateBuffer(&qbDesc, &qInit, &m_vbQuad))) { return false; }

    // per-instance vertex buffer (default, whole-buffer updated per frame)
    D3D11_BUFFER_DESC ibDesc{}; ibDesc.ByteWidth = m_instCap * (UINT)sizeof(Instance);
    ibDesc.Usage = D3D11_USAGE_DEFAULT; ibDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    if(FAILED(dev->CreateBuffer(&ibDesc, nullptr, &m_vbInst))) { return false; }

    // constant buffer
    D3D11_BUFFER_DESC cbDesc{}; cbDesc.ByteWidth = (UINT)sizeof(PBCB);
    cbDesc.Usage = D3D11_USAGE_DEFAULT; cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(dev->CreateBuffer(&cbDesc, nullptr, &m_cb))) { return false; }

    // shaders
    Microsoft::WRL::ComPtr<ID3DBlob> vsBlob, psBlob, err;
    if(FAILED(D3DCompile(kVsCode, strlen(kVsCode), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &vsBlob, &err))) { return false; }
    if(FAILED(D3DCompile(kPsCode, strlen(kPsCode), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &psBlob, &err))) { return false; }
    if(FAILED(dev->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, &m_vs))) { return false; }
    if(FAILED(dev->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, &m_ps))) { return false; }

    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA,   0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 0,  D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT,       1, 12, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLOR",    0, DXGI_FORMAT_R32G32B32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 2, DXGI_FORMAT_R32_FLOAT,       1, 28, D3D11_INPUT_PER_INSTANCE_DATA, 1},
    };
    if(FAILED(dev->CreateInputLayout(il, 5, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), &m_layout))) { return false; }

    D3D11_RASTERIZER_DESC rsDesc{};
    rsDesc.FillMode = D3D11_FILL_SOLID;
    rsDesc.CullMode = D3D11_CULL_NONE;
    if(FAILED(dev->CreateRasterizerState(&rsDesc, &m_rs))) { return false; }

    D3D11_DEPTH_STENCIL_DESC dsDesc{};
    dsDesc.DepthEnable = FALSE;
    dsDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if(FAILED(dev->CreateDepthStencilState(&dsDesc, &m_ds))) { return false; }

    D3D11_BLEND_DESC bd{};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if(FAILED(dev->CreateBlendState(&bd, &m_bs))) { return false; }

    return true;
}

void ParticleSystem::Render(ID3D11Device* dev, ID3D11DeviceContext* ctx,
                            const XMMATRIX& viewProj,
                            const XMFLOAT3& camRight,
                            const XMFLOAT3& camUp)
{
    if(ctx == nullptr) { return; }
    if(!EnsureGpu(dev)) { return; }

    const size_t cap = (size_t)m_instCap;
    static std::vector<Instance> instData;   // reused upload staging
    if(instData.size() < cap) { instData.resize(cap); }

    size_t n = m_active;
    for(size_t i = 0; i < n; ++i) {
        const Particle& p = m_pool[i];
        float a = (p.maxLife > 0.0f) ? (p.life / p.maxLife) : 0.0f;
        if(a > 1.0f) a = 1.0f;
        Instance& it = instData[i];
        it.center = p.pos;
        it.size   = p.size * (0.45f + 0.55f * a);
        it.color  = p.color;
        it.alpha  = a;
    }

    ctx->UpdateSubresource(m_vbInst.Get(), 0, nullptr, instData.data(), 0, 0);

    PBCB cb{};
    // HLSL cbuffer float4x4 must be stored transposed (DirectXMath row-vector convention).
    DirectX::XMStoreFloat4x4(&cb.viewProj, DirectX::XMMatrixTranspose(viewProj));
    cb.camRight = XMFLOAT4(camRight.x, camRight.y, camRight.z, 0.0f);
    cb.camUp    = XMFLOAT4(camUp.x, camUp.y, camUp.z, 0.0f);
    ctx->UpdateSubresource(m_cb.Get(), 0, nullptr, &cb, 0, 0);

    const UINT strides[2] = { (UINT)sizeof(QuadV), (UINT)sizeof(Instance) };
    const UINT offsets[2] = { 0, 0 };
    ID3D11Buffer* bufs[2] = { m_vbQuad.Get(), m_vbInst.Get() };

    ctx->IASetInputLayout(m_layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->IASetVertexBuffers(0, 2, bufs, strides, offsets);
    ctx->VSSetShader(m_vs.Get(), nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, m_cb.GetAddressOf());
    ctx->PSSetShader(m_ps.Get(), nullptr, 0);

    const float blendFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    ctx->RSSetState(m_rs.Get());
    ctx->OMSetDepthStencilState(m_ds.Get(), 0);
    ctx->OMSetBlendState(m_bs.Get(), blendFactor, 0xFFFFFFFF);

    ctx->DrawInstanced(6, (UINT)n, 0, 0);
}
