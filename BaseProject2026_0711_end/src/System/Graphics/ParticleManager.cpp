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

    if(l.find("throwtrail") != std::string::npos) {
        // pale streak behind a thrown item (unit: item radius). Runs until stopped.
        c.speedMin = 0.0f;  c.speedMax = 0.35f;
        c.lifetimeMin = 0.22f; c.lifetimeMax = 0.42f;
        c.size = 0.75f;
        c.endSize = 0.20f;
        c.color    = DirectX::XMFLOAT3(0.55f, 0.85f, 1.60f);
        c.colorEnd = DirectX::XMFLOAT3(0.12f, 0.25f, 0.70f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.20f;
        c.spread       = 0.35f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 230.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("justtrail") != std::string::npos) {
        // golden streak behind a perfectly timed throw (unit: item radius). Runs until stopped.
        c.speedMin = 0.0f;  c.speedMax = 0.35f;
        c.lifetimeMin = 0.22f; c.lifetimeMax = 0.42f;
        c.size = 0.75f;
        c.endSize = 0.20f;
        c.color    = DirectX::XMFLOAT3(0.80f, 0.52f, 0.12f);
        c.colorEnd = DirectX::XMFLOAT3(0.40f, 0.14f, 0.02f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.20f;
        c.spread       = 0.35f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 230.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("psythunder") != std::string::npos) {
        // crackling yellow sparks left behind by a fast straight shot
        // (unit: item radius, like the other psy* trails). Runs until stopped.
        c.speedMin = 0.6f;  c.speedMax = 2.6f;
        c.drag     = 3.0f;
        c.lifetimeMin = 0.30f; c.lifetimeMax = 0.75f;
        c.size = 0.26f;
        c.endSize = 0.10f;
        c.color    = DirectX::XMFLOAT3(1.80f, 1.50f, 0.35f);
        c.colorEnd = DirectX::XMFLOAT3(1.20f, 0.70f, 0.05f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.70f;
        c.spread       = 0.60f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 420.0f;
        c.initialBurst = 40;
        c.emitDuration = 0.0f;
    }
    else if(l.find("psybomber") != std::string::npos) {
        // heavy flames that cool down to dark smoke
        c.speedMin = 0.2f;  c.speedMax = 1.0f;
        c.lifetimeMin = 0.45f; c.lifetimeMax = 1.00f;
        c.size = 1.30f;
        c.endSize = 1.50f;
        c.color    = DirectX::XMFLOAT3(1.70f, 0.60f, 0.12f);
        c.colorEnd = DirectX::XMFLOAT3(0.12f, 0.09f, 0.09f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.colorVary  = 0.30f;
        c.cover      = 0.85f;
        c.spread       = 0.50f;
        c.rise         = 1.2f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 170.0f;
        c.initialBurst = 20;
        c.emitDuration = 0.0f;
    }
    else if(l.find("psychaser") != std::string::npos) {
        // black-violet smoke that hides what is behind a homing shot
        c.speedMin = 0.1f;  c.speedMax = 0.7f;
        c.lifetimeMin = 0.70f; c.lifetimeMax = 0.90f;
        c.size = 1.10f;
        c.endSize = 1.30f;
        c.color    = DirectX::XMFLOAT3(0.16f, 0.03f, 0.30f);
        c.colorEnd = DirectX::XMFLOAT3(0.03f, 0.00f, 0.07f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.95f;
        c.spread       = 0.35f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 130.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("darkburst") != std::string::npos) {
        // black-violet puff thrown out where a dark homing shot lands
        c.speedMin = 1.0f;  c.speedMax = 6.0f;
        c.drag     = 5.0f;
        c.lifetimeMin = 0.35f; c.lifetimeMax = 0.80f;
        c.size = 0.45f;
        c.endSize = 1.40f;
        c.color    = DirectX::XMFLOAT3(0.22f, 0.04f, 0.42f);
        c.colorEnd = DirectX::XMFLOAT3(0.03f, 0.00f, 0.07f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.90f;
        c.spread       = 0.10f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 0.0f;
        c.initialBurst = 60;
        c.emitDuration = 0.05f;
    }
    else if(l.find("psymeteor") != std::string::npos) {
        // blue flame streaming off a shot that climbs and then crashes down
        c.speedMin = 0.1f;  c.speedMax = 0.7f;
        c.lifetimeMin = 0.35f; c.lifetimeMax = 0.60f;
        c.size = 1.50f;
        c.endSize = 0.30f;
        c.color    = DirectX::XMFLOAT3(0.45f, 1.20f, 2.00f);
        c.colorEnd = DirectX::XMFLOAT3(0.05f, 0.20f, 1.20f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.60f;
        c.spread       = 0.40f;
        c.gravity      = DirectX::XMFLOAT3(0.0f, 0.0f, 0.0f);
        c.rate         = 240.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("fireorb") != std::string::npos) {
        // looping flame wrapped around an orb (sizes are for an orb of radius 1;
        // Play() scale = orb radius). Runs until stopped.
        c.speedMin = 0.2f;  c.speedMax = 0.9f;
        c.lifetimeMin = 0.25f; c.lifetimeMax = 0.60f;
        c.size = 1.5f;
        c.color    = DirectX::XMFLOAT3(1.50f, 0.85f, 0.30f);
        c.colorEnd = DirectX::XMFLOAT3(1.00f, 0.20f, 0.03f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.60f;
        c.spread       = 0.50f;
        c.rise         = 4.0f;
        c.rate         = 90.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("magicdust") != std::string::npos) {
        // fine pale powder drifting up from a magic circle (unit: circle radius).
        // Runs until stopped.
        c.speedMin = 0.05f; c.speedMax = 0.35f;
        c.lifetimeMin = 0.45f; c.lifetimeMax = 0.95f;
        c.size = 0.13f;
        c.endSize = 0.30f;
        c.color    = DirectX::XMFLOAT3(0.62f, 0.67f, 0.82f);
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.25f;
        c.disc         = 0.90f;
        c.spread       = 0.03f;
        c.rise         = 1.6f;
        c.rate         = 240.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("fireshell") != std::string::npos) {
        // looping flames licking the surface of a solid ball (unit: ball radius).
        // Kept sparse so the ball itself stays readable.
        c.speedMin = 0.1f;  c.speedMax = 0.5f;
        c.lifetimeMin = 0.25f; c.lifetimeMax = 0.60f;
        c.size = 0.90f;
        c.color    = DirectX::XMFLOAT3(1.45f, 0.75f, 0.22f);
        c.colorEnd = DirectX::XMFLOAT3(0.90f, 0.12f, 0.02f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.cover      = 0.60f;
        c.spread       = 0.10f;
        c.shell        = 1.0f;
        c.rise         = 4.0f;
        c.rate         = 150.0f;
        c.initialBurst = 0;
        c.emitDuration = 0.0f;
    }
    else if(l.find("blastsmoke") != std::string::npos) {
        // big soft puffs left behind by a blast (unit: blast radius)
        c.speedMin = 0.8f;  c.speedMax = 4.0f;
        c.drag     = 5.0f;
        c.lifetimeMin = 0.45f; c.lifetimeMax = 0.95f;
        c.size    = 0.80f;
        c.endSize = 1.70f;
        c.color    = DirectX::XMFLOAT3(0.44f, 0.41f, 0.40f);
        c.colorEnd = DirectX::XMFLOAT3(0.55f, 0.54f, 0.54f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.colorVary  = 0.30f;
        c.cover      = 0.42f;
        c.groundFade = 0.30f;
        c.spread       = 0.05f;
        c.rise         = 1.8f;
        c.rate         = 0.0f;
        c.initialBurst = 60;
        c.emitDuration = 0.05f;
        if(l.find("blue") != std::string::npos) {
            c.color    = DirectX::XMFLOAT3(0.16f, 0.26f, 0.46f);
            c.colorEnd = DirectX::XMFLOAT3(0.26f, 0.34f, 0.50f);
        }
    }
    else if(l.find("hitstars") != std::string::npos) {
        // little stars popping out of someone who lands on their backside
        // (unit: how far the stars fly)
        c.speedMin = 2.2f;  c.speedMax = 3.2f;
        c.drag     = 3.0f;
        c.lifetimeMin = 0.60f; c.lifetimeMax = 0.95f;
        c.size    = 0.62f;
        c.endSize = 0.60f;
        c.color    = DirectX::XMFLOAT3(1.00f, 0.88f, 0.20f);
        c.star       = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.rise         = 1.6f;
        c.rate         = 0.0f;
        c.initialBurst = 9;
        c.emitDuration = 0.05f;
    }
    else if(l.find("landdust") != std::string::npos) {
        // low ring of dust kicked up when a body hits the ground (unit: ring radius)
        c.speedMin = 3.0f;  c.speedMax = 7.0f;
        c.drag     = 5.0f;
        c.lifetimeMin = 0.30f; c.lifetimeMax = 0.75f;
        c.size    = 0.42f;
        c.endSize = 1.80f;
        c.color    = DirectX::XMFLOAT3(0.95f, 0.93f, 0.90f);
        c.scaleShape = true;
        c.evenSphere = true;
        c.colorVary  = 0.25f;
        c.cover      = 0.70f;
        c.groundFade = 0.05f;
        c.disc         = 0.40f;
        c.rise         = 0.5f;
        c.rate         = 0.0f;
        c.initialBurst = 30;
        c.emitDuration = 0.05f;
    }
    else if(l.find("fireblast") != std::string::npos) {
        // one-shot fireball that swells to the blast range (unit: blast radius):
        // travel = speed / drag, so the fastest flames stop at about 1.0.
        c.speedMin = 1.0f;  c.speedMax = 5.5f;
        c.drag     = 6.0f;
        c.lifetimeMin = 0.40f; c.lifetimeMax = 0.90f;
        c.size = 0.62f;
        c.color    = DirectX::XMFLOAT3(1.60f, 0.95f, 0.35f);
        c.colorEnd = DirectX::XMFLOAT3(0.60f, 0.16f, 0.06f);
        c.fadeColor  = true;
        c.scaleShape = true;
        c.evenSphere = true;
        c.colorVary  = 0.65f;
        c.cover      = 0.90f;
        c.groundFade = 0.20f;
        c.spread       = 0.05f;
        c.rise         = 0.5f;
        c.rate         = 0.0f;
        c.initialBurst = 320;
        c.emitDuration = 0.05f;
        if(l.find("blue") != std::string::npos) {
            c.color    = DirectX::XMFLOAT3(0.40f, 1.05f, 1.80f);
            c.colorEnd = DirectX::XMFLOAT3(0.04f, 0.14f, 0.75f);
        }
    }
    else if(l.find("hanabi") != std::string::npos || l.find("explos") != std::string::npos ||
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
    if(cfg.scaleShape) {
        cfg.speedMin *= s;
        cfg.speedMax *= s;
        cfg.spread   *= s;
        cfg.rise     *= s;
        cfg.shell    *= s;
        cfg.disc     *= s;
        cfg.groundFade *= s;
    }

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

void ParticleManager::SetAxis(int instanceId, const DirectX::XMFLOAT3& axis)
{
    auto it = m_instToEmitter.find(instanceId);
    if(it == m_instToEmitter.end()) { return; }
    m_sys.SetEmitterAxis(it->second.first, axis);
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
