// ASCII-only.
// ParticleManager implementation: presets + pool bridging the Effekseer seam to ParticleSystem.

#include "ParticleManager.h"
#include <string>
#include <cctype>

namespace {

ParticleConfig ConfigFor(const std::string& p)
{
    ParticleConfig c;   // warm-fire default
    std::string l = p;
    for(char& ch : l) { ch = (char)std::tolower((unsigned char)ch); }
    if(l.find("water") != std::string::npos || l.find("ice") != std::string::npos) {
        c.color   = DirectX::XMFLOAT3(0.20f, 0.50f, 1.00f);
        c.gravity = DirectX::XMFLOAT3(0.0f, -2.0f, 0.0f);
    } else if(l.find("heal") != std::string::npos || l.find("buff") != std::string::npos) {
        c.color   = DirectX::XMFLOAT3(0.30f, 1.00f, 0.40f);
        c.gravity = DirectX::XMFLOAT3(0.0f, 0.40f, 0.0f);
    } else if(l.find("smoke") != std::string::npos || l.find("dust") != std::string::npos) {
        c.color   = DirectX::XMFLOAT3(0.55f, 0.55f, 0.55f);
        c.speedMax = 1.4f;
        c.gravity = DirectX::XMFLOAT3(0.0f, 0.50f, 0.0f);
    }
    return c;
}

// e1 (native effects): structured, data-driven preset table used ONLY by the
// native game path (LoadNative). Kept separate from ConfigFor() so the
// continuous Effekseer-seam garnish (probe / legacy) is unaffected. Each entry
// is a full ParticleConfig (tunable: count/range via burstCount+spread,
// initial speed via speedMin/Max, acceleration via gravity, lifetime via
// lifetimeMin/Max, size via size, color/emissive via color, one-shot burst via
// initialBurst, single-vs-loop via emitDuration) selected by an effect-name
// token. This is the seed structure the later native-effect system will grow
// (textures/blend/rotation are the next e2 fields), NOT inline keyword hacks.
ParticleConfig NativePresetFor(const std::string& path)
{
    ParticleConfig c;
    std::string l = path;
    for(char& ch : l) { ch = (char)std::tolower((unsigned char)ch); }

    if(l.find("hanabi") != std::string::npos || l.find("explos") != std::string::npos ||
       l.find("bomb") != std::string::npos || l.find("crash") != std::string::npos) {
        // firework / explosion burst: bright warm core, short fast plume, gravity down
        c.speedMin = 2.5f;  c.speedMax = 6.5f;
        c.lifetimeMin = 0.45f; c.lifetimeMax = 1.00f;
        c.size = 0.55f;
        c.color   = DirectX::XMFLOAT3(1.60f, 0.75f, 0.25f);
        c.gravity = DirectX::XMFLOAT3(0.0f, -4.5f, 0.0f);
        c.spread       = 0.12f;
        c.rate         = 40.0f;
        c.initialBurst = 220;
        c.emitDuration = 0.35f;
    }
    else if(l.find("hit") != std::string::npos || l.find("knock") != std::string::npos ||
            l.find("impact") != std::string::npos) {
        // hit / impact flash: quick cyan-white ring, low gravity
        c.speedMin = 1.5f;  c.speedMax = 3.5f;
        c.lifetimeMin = 0.18f; c.lifetimeMax = 0.45f;
        c.size = 0.30f;
        c.color   = DirectX::XMFLOAT3(0.70f, 0.95f, 1.30f);
        c.gravity = DirectX::XMFLOAT3(0.0f, -2.0f, 0.0f);
        c.spread       = 0.05f;
        c.rate         = 30.0f;
        c.initialBurst = 90;
        c.emitDuration = 0.18f;
    }
    else if(l.find("spark") != std::string::npos || l.find("flame") != std::string::npos) {
        // sparks: small, fast, long-dropping flecks
        c.speedMin = 3.0f;  c.speedMax = 7.5f;
        c.lifetimeMin = 0.25f; c.lifetimeMax = 0.70f;
        c.size = 0.16f;
        c.color   = DirectX::XMFLOAT3(1.50f, 1.10f, 0.55f);
        c.gravity = DirectX::XMFLOAT3(0.0f, -8.0f, 0.0f);
        c.spread       = 0.04f;
        c.rate         = 60.0f;
        c.initialBurst = 45;
        c.emitDuration = 0.12f;
    }
    else {
        // generic small burst fallback (unknown native effect)
        c.speedMin = 1.0f;  c.speedMax = 2.5f;
        c.lifetimeMin = 0.30f; c.lifetimeMax = 0.70f;
        c.size = 0.25f;
        c.color   = DirectX::XMFLOAT3(1.00f, 0.60f, 0.25f);
        c.gravity = DirectX::XMFLOAT3(0.0f, -3.0f, 0.0f);
        c.spread       = 0.06f;
        c.rate         = 20.0f;
        c.initialBurst = 40;
        c.emitDuration = 0.25f;
    }
    return c;
}

}   // namespace

ParticleManager& ParticleManager::Get()
{
    static ParticleManager instance;
    return instance;
}

ParticleManager::ParticleManager()
{
}

ParticleManager::~ParticleManager()
{
}

int ParticleManager::Load(const char* path)
{
    int h = m_nextHandle++;
    m_presets[h] = ConfigFor(path ? std::string(path) : std::string());
    return h;
}

int ParticleManager::Load(const wchar_t* path)
{
    std::string a;
    if(path != nullptr) {
        while(*path != 0) { a.push_back((char)(unsigned char)*path); ++path; }   // ascii-fold keyword scan
    }
    int h = m_nextHandle++;
    m_presets[h] = ConfigFor(a);
    return h;
}

int ParticleManager::LoadNative(const std::string& path)
{
    // e1: resolve a native preset (never parses the .efk/.efkefc content).
    int h = m_nextHandle++;
    m_presets[h] = NativePresetFor(path);
    return h;
}

void ParticleManager::Reset()
{
    // e1: drop all live particles and emitters (scene change / safety). Loaded
    // preset handles stay valid so reused ComponentEffect resource handles work.
    m_sys.Clear();
    m_instToEmitter.clear();
}

void ParticleManager::Delete(int handle)
{
    m_presets.erase(handle);
}

int ParticleManager::Play(int handle, double x, double y, double z, double scale)
{
    int instanceId = m_nextInstance++;
    if(!m_enabled) { return instanceId; }

    ParticleConfig cfg;
    auto it = m_presets.find(handle);
    if(it != m_presets.end()) { cfg = it->second; }

    float s = (float)scale;
    if(s <= 0.0f) { s = 1.0f; }
    cfg.size *= s;

    DirectX::XMFLOAT3 pos((float)x, (float)y, (float)z);
    int emitterId = m_sys.AddEmitter(cfg, pos, cfg.rate);
    m_instToEmitter[instanceId] = std::make_pair(emitterId, cfg.rate);
    return instanceId;
}

void ParticleManager::Stop(int instanceId)
{
    auto it = m_instToEmitter.find(instanceId);
    if(it == m_instToEmitter.end()) { return; }
    m_sys.KillEmitter(it->second.first);
    m_instToEmitter.erase(it);
}

void ParticleManager::SetPos(int instanceId, double x, double y, double z)
{
    auto it = m_instToEmitter.find(instanceId);
    if(it == m_instToEmitter.end()) { return; }
    m_sys.SetEmitterPos(it->second.first, DirectX::XMFLOAT3((float)x, (float)y, (float)z));
}

void ParticleManager::SetScale(int instanceId, double x, double y, double z) { (void)instanceId; (void)x; (void)y; (void)z; }
void ParticleManager::SetRotation(int instanceId, double x, double y, double z) { (void)instanceId; (void)x; (void)y; (void)z; }

void ParticleManager::SetSpeed(int instanceId, double speed)
{
    auto it = m_instToEmitter.find(instanceId);
    if(it == m_instToEmitter.end()) { return; }
    float r = it->second.second * (float)speed;   // speed 0 pauses emission
    m_sys.SetEmitterRate(it->second.first, r);
}

int ParticleManager::IsPlaying(int instanceId)
{
    auto it = m_instToEmitter.find(instanceId);
    if(it == m_instToEmitter.end()) { return 0; }
    return m_sys.EmitterAlive(it->second.first) ? 1 : 0;
}

void ParticleManager::Enable(ID3D11Device* dev)
{
    if(dev == nullptr) { return; }
    if(!m_initedSys) {
        if(!m_sys.Initialize(4096)) { return; }
        m_initedSys = true;
    }
    m_enabled = true;
}

void ParticleManager::Disable()
{
    m_enabled = false;
    m_sys.Clear();
    m_instToEmitter.clear();
}

void ParticleManager::Update(float dt)
{
    if(!m_enabled) { return; }
    m_sys.Update(dt);
}

void ParticleManager::Render(ID3D11Device* dev, ID3D11DeviceContext* ctx,
                             const DirectX::XMMATRIX& viewProj,
                             const DirectX::XMFLOAT3& camRight,
                             const DirectX::XMFLOAT3& camUp)
{
    if(!m_enabled) { return; }
    m_sys.Render(dev, ctx, viewProj, camRight, camUp);
}
