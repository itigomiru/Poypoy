// ASCII-only.
// Stage4 E1 native effects game-flow bridge. Mirrors NativeModelRegistry's E0
// sandwich and camera acquisition; owns no device/swapchain and never touches
// the DxLib draw/input/collision path. See NativeEffects.h.

#include "System/Graphics/NativeEffects.h"

#include "System/Graphics/Render.h"
#include "System/Graphics/Texture.h"
#include "System/Graphics/ParticleManager.h"
#include "System/Component/ComponentCamera.h"
#include "System/Component/ComponentEffect.h"
#include "System/Scene.h"

#include <cstdio>
#include <vector>
#include <cstdarg>

using Microsoft::WRL::ComPtr;
using namespace DirectX;

namespace NativeEffects {

namespace {

// Stage4 promotion: native particle effects are now the DEFAULT path (the
// Effekseer stub is inert anyway). Opt out with --no-native-effects.
bool g_flag = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl == nullptr || wcsstr(cl, L"--no-native-effects") == nullptr;
}();

// Dev verification log gate. Default OFF; enable with --dx11-logs.
bool g_log = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--dx11-logs") != nullptr;
}();

// Dev-only visual test (`--e1-autofire`, needs --native-effects): spawns a
// timed Explosion/Hit/Spark cycle at a camera-forward point so the render
// pipeline can be screenshotted without scripting gameplay. Not a gameplay
// feature, not on by default, does not touch collision/inputs/game logic.
bool g_autofire = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--e1-autofire") != nullptr;
}();

// e1.2 verification hook (`--e12-test`, needs `--native-effects`, default OFF):
// fires the REAL production effect entry point ComponentEffect::Object::Create()
// -- the exact call Bomb::Explode / Crate::Break / ComponentKnockback make -- at
// a camera-forward world point, so the burst is exercised THROUGH ComponentEffect
// (EffectObject -> ComponentEffect::Play -> NativeEffects), NOT ParticleManager
// directly. Dev-only, not gameplay, does not touch collision/damage/game logic.
// Preset select: `--e12-test` cycles hanabi then hit; `--e12-test=hit` hits only;
// `--e12-test=hanabi` hanabi only.
bool g_test12      = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--e12-test") != nullptr;
}();

// e1.2 load-test aid: `--e12-spam` fires the ComponentEffect path every ~0.08s
// (rapid overlapping bursts) to stress the particle pool / memory / scene reset.
bool g_test12_spam = [] {
    const wchar_t* cl = GetCommandLineW();
    return cl != nullptr && wcsstr(cl, L"--e12-spam") != nullptr;
}();
int  g_test12_mode = [] {    // 0=cycle(hanabi,hit) 1=hanabi only 2=hit only
    const wchar_t* cl = GetCommandLineW();
    if(cl == nullptr)
        return 0;
    if(wcsstr(cl, L"--e12-test=hit") != nullptr)
        return 2;
    if(wcsstr(cl, L"--e12-test=hanabi") != nullptr)
        return 1;
    return 0;
}();

bool             g_inited     = false;
// Blast domes: swell quickly, stay long enough to read the range, then fade.
constexpr float DOME_GROW_TIME = 0.28f;
constexpr float DOME_FADE_FROM = 0.30f;
constexpr float DOME_LIFE      = 0.55f;
// Hit bubbles: gone almost as soon as they are seen.
constexpr float SHOCK_LIFE     = 0.22f;

// Light cast on the surroundings. Ranges are multiples of the size of the effect.
constexpr float CIRCLE_LIGHT_RANGE = 2.2f;
constexpr float CIRCLE_LIGHT_POWER = 5.0f;
constexpr float CIRCLE_LIGHT_LIFT  = 0.35f;    // height over the circle, share of its radius
constexpr float SPHERE_LIGHT_RANGE = 5.0f;
constexpr float SPHERE_LIGHT_POWER = 4.0f;
constexpr float DOME_LIGHT_RANGE   = 2.6f;
constexpr float DOME_LIGHT_POWER   = 9.0f;
constexpr float DOME_LIGHT_LIFT    = 0.4f;
constexpr float SHOCK_LIGHT_RANGE  = 3.0f;
constexpr float SHOCK_LIGHT_POWER  = 2.5f;
constexpr float RIBBON_LIGHT_RANGE = 12.0f;    // multiple of the head width
constexpr float RIBBON_LIGHT_POWER = 2.5f;
constexpr int   RIBBON_LIGHTS      = 4;        // lights spread along one ribbon

struct Dome {
    XMFLOAT3 center;
    float    radius;
    float    ground_y;
    float    time;
    XMFLOAT3 color;
};
std::vector<Dome>       g_domes;
struct Shock {
    XMFLOAT3 center;
    float    radius;
    float    time;
};
std::vector<Shock>      g_shocks;
std::vector<SkyLook>    g_skies;      // submitted for this frame
std::vector<SphereLook> g_spheres;    // submitted for this frame
std::vector<CircleLook> g_circles;    // submitted for this frame
std::vector<WallLook>   g_walls;      // submitted for this frame
std::vector<RibbonLook> g_ribbons;    // submitted for this frame
std::vector<PointLight> g_lights;     // submitted for this frame

const void*      g_last_scene = nullptr;    // scene-change particle reset

//! @brief Row-major engine matrix -> XMMATRIX (same as NativeModelRegistry).
XMMATRIX loadXM(const matrix& m)
{
    const XMFLOAT4X4& f = *reinterpret_cast<const XMFLOAT4X4*>(&m);
    return XMLoadFloat4x4(&f);
}

void e1Log(const char* fmt, ...)
{
    static FILE* f = nullptr;
    if(!g_log)
        return;
    if(f == nullptr) {
        if(fopen_s(&f, "e1_native_effects.log", "at") != 0)
            return;
    }
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fflush(f);
}

}    // namespace

bool Enabled()
{
    return g_flag;
}

void Init()
{
    if(!g_flag || g_inited)
        return;
    g_inited = true;
    ID3D11Device* dev = GetD3DDevice();
    if(dev != nullptr)
        ParticleManager::Get().Enable(dev);
    bool ok = ParticleManager::Get().Enabled();
    e1Log("Init dev=%p enableOK=%d\n", (void*)dev, (int)ok);
}

void Update(float dt)
{
    if(!g_flag)
        return;
    ParticleManager& pm = ParticleManager::Get();
    if(!pm.Enabled() || dt <= 0.0f)
        return;
    if(Scene::IsPause())
        return;    // paused: particles freeze with the game
    pm.Update(dt);

    for(Dome& dome : g_domes) dome.time += dt;
    std::erase_if(g_domes, [](const Dome& dome) { return dome.time >= DOME_LIFE; });
    for(Shock& shock : g_shocks) shock.time += dt;
    std::erase_if(g_shocks, [](const Shock& shock) { return shock.time >= SHOCK_LIFE; });

    // Dev-only visual scaffold (`--e1-autofire`): a timed Explosion/Hit/Spark
    // cycle at a fixed distance in front of the current game camera, so the
    // production HDR/camera render path can be screenshotted deterministically.
    if(g_autofire) {
        static float      s_timer = 0.0f;
        static int        s_kind  = 0;
        static int        s_cache[3] = { 0, 0, 0 };
        s_timer += dt;
        if(s_timer >= 1.1f) {
            s_timer = 0.0f;
            auto cam = ComponentCamera::GetCurrentCamera().lock();
            if(cam) {
                XMFLOAT4X4 vm;
                XMStoreFloat4x4(&vm, loadXM(cam->GetViewMatrix()));
                XMFLOAT3 fwd(vm._13, vm._23, vm._33);    // col2 = forward (row-major view)
                XMFLOAT3 up (vm._12, vm._22, vm._32);    // col1 = up
                float3   ep = cam->GetPosition();
                const float d = 6.0f;
                XMFLOAT3 p(ep.x + fwd.x * d + up.x * 0.6f,
                          ep.y + fwd.y * d + up.y * 0.6f,
                          ep.z + fwd.z * d + up.z * 0.6f);
                const char* names[3] = { "explosion.efkefc", "hit.efkefc", "spark.efkefc" };
                if(s_cache[s_kind] == 0)
                    s_cache[s_kind] = LoadPreset(names[s_kind]);
                Play(s_cache[s_kind], p, 1.0f);
                s_kind = (s_kind + 1) % 3;
            }
        }
    }

    // e1.2: fire the REAL production path ComponentEffect::Object::Create()
    // (EffectObject -> ComponentEffect::Play -> NativeEffects), NOT PM::Play.
    if(g_test12) {
        static float s_t   = 0.0f;
        static int   s_seq = 0;
        s_t += dt;
        const float fire = g_test12_spam ? 0.08f : 1.6f;
        if(s_t >= fire) {
            s_t = 0.0f;
            int mode = g_test12_mode;
            if(mode == 0) { mode = (s_seq % 2 == 0) ? 1 : 2; ++s_seq; }
            auto cam = ComponentCamera::GetCurrentCamera().lock();
            if(cam) {
                XMFLOAT4X4 vm;
                XMStoreFloat4x4(&vm, loadXM(cam->GetViewMatrix()));
                XMFLOAT3 fwd(vm._13, vm._23, vm._33);    // col2 = forward (row-major view)
                XMFLOAT3 up (vm._12, vm._22, vm._32);    // col1 = up
                float3   ep = cam->GetPosition();
                // dev aid: same basis the proven autofire uses (forward into scene +
                // slight up), so the burst lands in the on-screen view frustum.
                const float d = 5.0f;
                float3 p(ep.x + fwd.x * d + up.x * 0.8f,
                         ep.y + fwd.y * d + up.y * 0.8f,
                         ep.z + fwd.z * d + up.z * 0.8f);
                if(mode == 2) {
                    ComponentEffect::Object::Create("data/Game/Models/Effect/hit.efkefc", p, float3(0, 0, 0), float3(8.0f, 8.0f, 8.0f));
                    e1Log("e12 fire hit\n");
                }
                else {
                    ComponentEffect::Object::Create("data/Game/Models/Effect/hanabi.efkefc", p, float3(0, 0, 0), float3(4.0f, 4.0f, 4.0f));
                    e1Log("e12 fire hanabi\n");
                }
            }
        }
    }
}

void DrawPass(Texture* hdr_rt)
{
    if(!g_flag)
        return;

    ParticleManager& pm = ParticleManager::Get();
    if(!pm.Enabled())
        return;

    std::vector<SphereLook> spheres;
    std::vector<CircleLook> circles;
    std::vector<WallLook>   walls;
    std::vector<SkyLook>    skies;
    std::vector<RibbonLook> ribbons;
    ribbons.swap(g_ribbons);
    skies.swap(g_skies);
    walls.swap(g_walls);
    circles.swap(g_circles);
    spheres.swap(g_spheres);    // valid for one frame even when nothing can be drawn

    // Safety: on scene change, drop leftover particles so nothing leaks across
    // scenes (they also expire on their own within a second, but this is clean).
    const Scene::Base* cur = Scene::GetCurrentScene();
    if(cur != g_last_scene) {
        g_last_scene = cur;
        if(hdr_rt != nullptr)
            Reset();       // skip the very first frame's clear (no particles yet anyway)
    }

    if(pm.ActiveCount() == 0 && spheres.empty() && circles.empty() && walls.empty() && g_domes.empty() && g_shocks.empty() && skies.empty() && ribbons.empty())
        return;    // nothing to draw

    ID3D11Device*        dev = GetD3DDevice();
    ID3D11DeviceContext* ctx = GetD3DDeviceContext();
    Texture*             ds  = GetDepthStencil();
    ID3D11RenderTargetView*  rtv = hdr_rt != nullptr ? hdr_rt->rtv() : nullptr;
    ID3D11DepthStencilView*  dsv = ds != nullptr ? ds->dsv() : nullptr;
    u32 w = hdr_rt != nullptr ? hdr_rt->width() : 0;
    u32 h = hdr_rt != nullptr ? hdr_rt->height() : 0;

    auto cam = ComponentCamera::GetCurrentCamera().lock();
    if(dev == nullptr || ctx == nullptr || rtv == nullptr || w == 0 || h == 0 || !cam)
        return;

    XMMATRIX view = loadXM(cam->GetViewMatrix());
    XMMATRIX proj = loadXM(cam->GetProjectionMatrix());
    XMMATRIX vp   = XMMatrixMultiply(view, proj);    // row-vector: world -> view -> proj

    // World-space camera basis from the view matrix columns (row-major math).
    XMFLOAT4X4 vm;
    XMStoreFloat4x4(&vm, view);
    XMFLOAT3 camRight(vm._11, vm._21, vm._31);
    XMFLOAT3 camUp(vm._12, vm._22, vm._32);

    static bool logged = false;
    if(!logged) {
        logged = true;
        e1Log("first draw active=%zu rt=%d dsv=%d %ux%u camRight=(%.2f,%.2f,%.2f)\n",
              pm.ActiveCount(), (int)(rtv != nullptr), (int)(dsv != nullptr), w, h,
              camRight.x, camRight.y, camRight.z);
    }

    DxLib::RenderVertex();    // E0: flush pending DxLib geometry first

    ctx->OMSetRenderTargets(1, &rtv, dsv);
    D3D11_VIEWPORT vpd{ 0.0f, 0.0f, (FLOAT)w, (FLOAT)h, 0.0f, 1.0f };
    ctx->RSSetViewports(1, &vpd);
    D3D11_RECT sc{ 0, 0, (LONG)w, (LONG)h };
    ctx->RSSetScissorRects(1, &sc);

    const float3   ep = cam->GetPosition();
    const XMFLOAT3 eye(ep.x, ep.y, ep.z);

    for(const SkyLook& look : skies) NativeSky::Draw(dev, ctx, vp, eye, look);    // behind everything

    for(const WallLook& look : walls) NativeWall::Draw(dev, ctx, vp, camRight, camUp, look);

    // Circles lie under the dust they give off.
    for(const CircleLook& look : circles) NativeCircle::Draw(dev, ctx, vp, look);

    // Particles first: glass balls and domes must stay readable through the fire.
    if(pm.ActiveCount() > 0)
        pm.Render(dev, ctx, vp, camRight, camUp);
    for(const RibbonLook& look : ribbons) NativeRibbon::Draw(dev, ctx, vp, eye, look);    // submission order: later ones on top
    for(const SphereLook& look : spheres) NativeSphere::Draw(dev, ctx, vp, eye, look);
    for(const Shock& shock : g_shocks) {
        const float rate = shock.time / SHOCK_LIFE;
        const float rest = 1.0f - rate;

        SphereLook look;
        look.center  = shock.center;
        look.radius  = shock.radius * (1.0f - rest * rest * rest);
        look.color   = XMFLOAT3(1.0f, 0.95f, 0.80f);
        look.opacity = rest;
        look.body    = 0.02f;
        look.rim     = 1.1f;
        NativeSphere::Draw(dev, ctx, vp, eye, look);
    }
    for(const Dome& dome : g_domes) {
        const float grow = (std::min)(dome.time / DOME_GROW_TIME, 1.0f);
        const float rest = 1.0f - grow;
        const float fade = (dome.time - DOME_FADE_FROM) / (DOME_LIFE - DOME_FADE_FROM);

        SphereLook look;
        look.center    = dome.center;
        look.radius    = dome.radius * (1.0f - rest * rest * rest);    // fast start, slow end
        look.color     = dome.color;
        look.opacity   = 1.0f - (std::max)(fade, 0.0f);
        look.body      = 0.10f;
        look.rim       = 0.55f;
        look.band      = 0.75f;
        look.groundY   = dome.ground_y;
        look.bandWidth = dome.radius * 0.05f;
        NativeSphere::Draw(dev, ctx, vp, eye, look);
    }

    DxLib::RefreshDxLibDirect3DSetting();    // E0: restore DxLib state
}

std::vector<PointLight> CollectLights()
{
    std::vector<PointLight> lights;
    if(!g_flag)
        return lights;

    for(const PointLight& light : g_lights) NativeLights::Add(lights, light);
    g_lights.clear();

    for(const Dome& dome : g_domes) {
        const float rest = 1.0f - dome.time / DOME_LIFE;
        const XMFLOAT3 position(dome.center.x, dome.center.y + dome.radius * DOME_LIGHT_LIFT, dome.center.z);
        NativeLights::Add(lights, { position, dome.radius * DOME_LIGHT_RANGE, dome.color, DOME_LIGHT_POWER * rest });
    }
    for(const Shock& shock : g_shocks)
        NativeLights::Add(lights, { shock.center, shock.radius * SHOCK_LIGHT_RANGE, XMFLOAT3(1.0f, 0.95f, 0.80f), SHOCK_LIGHT_POWER * (1.0f - shock.time / SHOCK_LIFE) });
    for(const CircleLook& look : g_circles) {
        const float    lift = look.radius * CIRCLE_LIGHT_LIFT;
        const XMFLOAT3 position(look.center.x + look.normal.x * lift, look.center.y + look.normal.y * lift, look.center.z + look.normal.z * lift);
        NativeLights::Add(lights, { position, look.radius * CIRCLE_LIGHT_RANGE, look.color, CIRCLE_LIGHT_POWER * look.opacity * look.light });
    }
    for(const SphereLook& look : g_spheres) {
        if(look.highlight <= 0.0f)    // a glint means glass, not a glow
            NativeLights::Add(lights, { look.center, look.radius * SPHERE_LIGHT_RANGE, look.color, SPHERE_LIGHT_POWER * look.opacity });
    }
    for(const RibbonLook& look : g_ribbons) {
        if(look.count < 2 || look.light <= 0.0f)
            continue;
        for(int i = 0; i < RIBBON_LIGHTS; ++i) {
            const float rate  = static_cast<float>(i) / (RIBBON_LIGHTS - 1);
            const float width = look.headWidth + (look.tailWidth - look.headWidth) * rate;
            const float alpha = look.headAlpha + (look.tailAlpha - look.headAlpha) * rate;
            const int   point = static_cast<int>(rate * (look.count - 1));
            NativeLights::Add(lights, { look.points[point], width * RIBBON_LIGHT_RANGE, look.color, RIBBON_LIGHT_POWER * alpha * look.light });
        }
    }
    return lights;
}

void Reset()
{
    if(!g_flag)
        return;
    ParticleManager::Get().Reset();
    g_domes.clear();
    g_shocks.clear();
}

void Shutdown()
{
    if(!g_flag)
        return;
    ParticleManager::Get().Disable();
    NativeSphere::Shutdown();
    NativeCircle::Shutdown();
    NativeWall::Shutdown();
    NativeSky::Shutdown();
    NativeRibbon::Shutdown();
    NativeLights::Shutdown();
    g_shocks.clear();
    g_skies.clear();
    g_domes.clear();
    g_spheres.clear();
    g_circles.clear();
    g_walls.clear();
    g_ribbons.clear();
    g_lights.clear();
    g_inited = false;
}

int LoadPreset(const std::string& path)
{
    if(!g_flag)
        return 0;
    return ParticleManager::Get().LoadNative(path);
}

int Play(int preset_handle, const DirectX::XMFLOAT3& pos, float scale)
{
    if(!g_flag || preset_handle == 0)
        return -1;
    return ParticleManager::Get().Play(preset_handle, pos.x, pos.y, pos.z, scale);
}

void SetPosition(int instance, const DirectX::XMFLOAT3& pos)
{
    if(g_flag)
        ParticleManager::Get().SetPos(instance, pos.x, pos.y, pos.z);
}

void SetAxis(int instance, const DirectX::XMFLOAT3& axis)
{
    if(g_flag)
        ParticleManager::Get().SetAxis(instance, axis);
}

void Stop(int instance)
{
    if(g_flag)
        ParticleManager::Get().Stop(instance);
}

bool IsPlaying(int instance)
{
    return g_flag && ParticleManager::Get().IsPlaying(instance) != 0;
}

void DrawSphere(const SphereLook& look)
{
    if(g_flag)
        g_spheres.push_back(look);
}

void DrawCircle(const CircleLook& look)
{
    if(g_flag)
        g_circles.push_back(look);
}

void DrawLight(const PointLight& light)
{
    if(g_flag)
        g_lights.push_back(light);
}

void DrawWall(const WallLook& look)
{
    if(g_flag)
        g_walls.push_back(look);
}

void DrawRibbon(const RibbonLook& look)
{
    if(g_flag)
        g_ribbons.push_back(look);
}

void PlayDome(const DirectX::XMFLOAT3& center, float radius, float ground_y, const DirectX::XMFLOAT3& color)
{
    if(g_flag && radius > 0.0f)
        g_domes.push_back({ center, radius, ground_y, 0.0f, color });
}

void PlayShock(const DirectX::XMFLOAT3& center, float radius)
{
    if(g_flag && radius > 0.0f)
        g_shocks.push_back({ center, radius, 0.0f });
}

void DrawSky(const SkyLook& look)
{
    if(g_flag)
        g_skies.push_back(look);
}

}    // namespace NativeEffects
