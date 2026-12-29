#pragma once

// ASCII-only.
// Reusable CPU particle system with a DX11 instanced-billboard renderer.
// Self-contained (no DxLib, no global state): the probe validates it, the
// ComponentEffect seam drives it in-game, and Stage 4's swapchain renders it.

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <vector>
#include <random>

struct ParticleConfig {
    int    maxParticles   = 4096;
    int    burstCount     = 200;   // particles per Emit() when count==0
    float  speedMin       = 1.2f;
    float  speedMax       = 3.0f;
    float  lifetimeMin    = 0.6f;
    float  lifetimeMax    = 1.1f;
    float  size           = 0.35f;
    float  rate           = 120.0f;        // particles/sec for continuous emitters
    DirectX::XMFLOAT3 color   = { 1.0f, 0.55f, 0.18f };
    DirectX::XMFLOAT3 gravity = { 0.0f, -3.5f, 0.0f };
    float  spread         = 0.03f;  // spawn jitter radius

    // e1 (native effects): one-shot burst + bounded-lifetime emitter fields.
    // initialBurst  : particles spawned at the emitter origin the instant the
    //                 emitter is created (a "burst"). 0 = no burst.
    // emitDuration  : seconds the emitter keeps producing before it is
    //                 auto-killed. 0 = runs until explicitly killed
    //                 (continuous), preserving the pre-e1 behavior.
    int    initialBurst   = 0;
    float  emitDuration   = 0.0f;

    // Flame-like looks. Defaults keep the look of every other preset.
    // rise       : upward speed added to every particle at spawn.
    // colorEnd   : color a particle fades to (used only when fadeColor).
    // scaleShape : Play() scale also applies to speed/spread/rise, not only size.
    // shell      : spawn distance from the origin along the launch direction
    //              (0 = at the origin), for flames that sit on a solid surface.
    // drag       : velocity damping per second (fast start, slow end).
    // cover      : how much a particle hides what is behind it (0 = pure light).
    //              Higher values keep reds from turning pink on bright ground.
    // colorVary  : per-particle random darkening (0 = none, 1 = down to black).
    // evenSphere : launch directions spread evenly over a sphere (the default
    //              favors the corners of a cube).
    float  rise           = 0.0f;
    // disc       : spawn anywhere on a horizontal disc of this radius (0 = off).
    float  disc           = 0.0f;
    // star       : draw a spinning five-pointed star instead of a soft round puff.
    bool   star           = false;
    // endSize    : size a particle ends at, relative to its start (>1 = swells).
    // groundFade : height above y=0 over which a particle fades in, so big soft
    //              puffs do not end in a hard line on the ground (0 = off).
    float  endSize        = 0.45f;
    float  groundFade     = 0.0f;
    float  colorVary      = 0.0f;
    bool   evenSphere     = false;
    float  cover          = 0.35f;
    float  shell          = 0.0f;
    float  drag           = 0.0f;
    DirectX::XMFLOAT3 colorEnd = { 0.0f, 0.0f, 0.0f };
    bool   fadeColor      = false;
    bool   scaleShape     = false;
};

class ParticleSystem {
public:
    ParticleSystem();
    ~ParticleSystem();

    ParticleSystem(const ParticleSystem&) = delete;
    ParticleSystem& operator=(const ParticleSystem&) = delete;

    // Allocate the fixed particle pool. Must be called before Emit/Render.
    bool Initialize(unsigned maxParticles);

    void SetConfig(const ParticleConfig& cfg);

    // Spawn a burst at the origin (count 0 uses config burstCount).
    void Emit(const DirectX::XMFLOAT3& origin, int count = 0);

    // Continuous emitters: spawn rate (particles/sec) from a movable position.
    // Used to model looping effects that follow an object (SetEmitterPos each frame).
    int  AddEmitter(const ParticleConfig& cfg, const DirectX::XMFLOAT3& pos, float rate);
    void SetEmitterPos(int id, const DirectX::XMFLOAT3& pos);
    //! Turn the emitter: its disc faces `axis` and rise pushes along it (unit vector, default up).
    void SetEmitterAxis(int id, const DirectX::XMFLOAT3& axis);
    void SetEmitterRate(int id, float rate);
    void KillEmitter(int id);
    bool EmitterAlive(int id) const;

    // Advance simulation by dt seconds (emit from emitters, integrate, expire).
    void Update(float dt);

    // Render active particles as additive camera-facing billboards.
    void Render(ID3D11Device* dev, ID3D11DeviceContext* ctx,
                const DirectX::XMMATRIX& viewProj,
                const DirectX::XMFLOAT3& camRight,
                const DirectX::XMFLOAT3& camUp);

    size_t ActiveCount() const { return m_active; }
    void   Clear();

private:
    struct Particle {
        DirectX::XMFLOAT3 pos;
        DirectX::XMFLOAT3 vel;
        float life;
        float maxLife;
        float size;
        DirectX::XMFLOAT3 color;
        DirectX::XMFLOAT3 colorEnd;
        float drag;
        float cover;
        float endSize;
        float groundFade;
        float star;         // 0 = round puff, otherwise the star angle at birth (always > 0)
    };

    struct Instance {   // per-instance GPU payload (44 bytes)
        DirectX::XMFLOAT3 center;
        float             size;
        DirectX::XMFLOAT3 color;
        float             alpha;
        float             cover;
        float             groundFade;
        float             star;
    };

    bool EnsureGpu(ID3D11Device* dev);
    void SpawnOne(const ParticleConfig& cfg, const DirectX::XMFLOAT3& origin,
                  const DirectX::XMFLOAT3& axis = { 0.0f, 1.0f, 0.0f });

    struct Emitter {
        ParticleConfig     cfg;
        DirectX::XMFLOAT3  pos;
        DirectX::XMFLOAT3  axis = { 0.0f, 1.0f, 0.0f };    // direction of disc normal and rise
        float              rate;
        float              acc;
        float              elapsed = 0.0f;   // e1: seconds since creation (emitDuration auto-kill)
        bool               alive;
        int                id;
    };

    std::vector<Particle>   m_pool;
    std::vector<Emitter>    m_emitters;
    size_t                  m_active = 0;   // particles are compacted in [0, m_active)
    ParticleConfig          m_cfg;
    int                     m_nextEmitterId = 1;
    std::mt19937            m_rng;

    ID3D11Device*                    m_dev    = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Buffer>            m_vbQuad;
    Microsoft::WRL::ComPtr<ID3D11Buffer>            m_vbInst;
    Microsoft::WRL::ComPtr<ID3D11Buffer>            m_cb;
    Microsoft::WRL::ComPtr<ID3D11VertexShader>      m_vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>       m_ps;
    Microsoft::WRL::ComPtr<ID3D11InputLayout>       m_layout;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState>   m_rs;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_ds;
    Microsoft::WRL::ComPtr<ID3D11BlendState>        m_bs;
    unsigned            m_instCap = 0;
};
