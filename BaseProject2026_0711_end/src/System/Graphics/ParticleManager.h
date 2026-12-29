#pragma once

// ASCII-only.
// Singleton that connects the Effekseer call seam (Load/Play/SetPos/...) to the
// reusable ParticleSystem. Disabled by default so the working DxLib game is
// unchanged; Stage 4's DX11 render loop calls Enable() then Update()/Render()
// with the real device, context and camera. Safe and reversible.

#include "Particle.h"
#include <unordered_map>
#include <utility>
#include <string>

class ParticleManager {
public:
    static ParticleManager& Get();

    ParticleManager(const ParticleManager&) = delete;
    ParticleManager& operator=(const ParticleManager&) = delete;

    // Seam API (mirrors EffekseerForDXLib). No-ops / inert handles when disabled.
    int  Load(const char* path);
    int  Load(const wchar_t* path);
    void Delete(int handle);
    int  Play(int handle, double x, double y, double z, double scale);
    void Stop(int instanceId);
    void SetPos(int instanceId, double x, double y, double z);
    void SetAxis(int instanceId, const DirectX::XMFLOAT3& axis);
    void SetScale(int instanceId, double x, double y, double z);
    void SetRotation(int instanceId, double x, double y, double z);
    void SetSpeed(int instanceId, double speed);
    int  IsPlaying(int instanceId);

    // Realtime hooks used by the future DX11 loop (not the legacy Effekseer hooks).
    void Enable(ID3D11Device* dev);
    void Disable();
    bool Enabled() const { return m_enabled; }
    void Update(float dt);
    void Render(ID3D11Device* dev, ID3D11DeviceContext* ctx,
                const DirectX::XMMATRIX& viewProj,
                const DirectX::XMFLOAT3& camRight,
                const DirectX::XMFLOAT3& camUp);

    size_t ActiveCount() const { return m_sys.ActiveCount(); }

    // e1 (native effects): resolve a built-in named preset (no .efk/.efkefc
    // parsing) and return a handle for Play(); and drop all live particles and
    // emitters (scene change / safety) while keeping the loaded preset table.
    int  LoadNative(const std::string& path);
    void Reset();

private:
    ParticleManager();
    ~ParticleManager();

    ParticleSystem              m_sys;
    std::unordered_map<int, ParticleConfig> m_presets;
    std::unordered_map<int, std::pair<int, float>> m_instToEmitter;   // instanceId -> (emitterId, baseRate)
    int  m_nextHandle   = 1;
    int  m_nextInstance = 1;
    bool m_enabled      = false;
    bool m_initedSys    = false;
};
