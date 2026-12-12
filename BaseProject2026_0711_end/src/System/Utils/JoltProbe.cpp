//---------------------------------------------------------------------------
//! Jolt collision path headless smoke probe (Stage 4 groundwork).
//! Boots physics::Engine, adds a static terrain box through the same
//! physics::createRigidBody entry the game uses, then validates a downward
//! ray hits (with expected distance) while off-footprint / upward rays miss.
//! Pure CPU Jolt, no window, no game scene. Run with --jolt-probe.
//! ASCII comments only.
//---------------------------------------------------------------------------
#include "System/Geometry.h"
#include "System/Physics/PhysicsEngine.h"
#include "System/Physics/PhysicsLayer.h"
#include "System/Physics/RigidBody.h"
#include "System/Physics/Shape.h"
#include "System/Graphics/FbxGeometry.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/PhysicsMaterialSimple.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <string>

//---------------------------------------------------------------------------
//! ProbeFbxMeshShape: load an FBX, bake absolute node transforms into
//! model-space vertices, optionally apply a uniform game scale exactly once,
//! build a Jolt static MeshShape body, and validate multi-point downward rays
//! against the resulting AABB. Returns true when load, geometry, shape, body
//! and at least one in-range ray hit all succeed. The body is removed before
//! returning so repeated calls do not interfere. Scale is applied here at shape
//! build (mirroring shape::Mesh) and is never baked into the FBX extraction,
//! so there is no double application.
//---------------------------------------------------------------------------
static bool ProbeFbxMeshShape(const std::string& tag, const char* path, float gameScale,
                              bool applyScale, const std::function<void(const std::string&)>& log)
{
    FbxGeometry geo;
    if(!geo.load(path)) {
        log(tag + " load FAIL: " + geo.error());
        return false;
    }

    log(tag + " meshes=" + std::to_string(geo.meshCount()) +
        " verts=" + std::to_string(geo.vertexCount()) +
        " tris=" + std::to_string(geo.triangleCount()));
    log(tag + " degenSkipped=" + std::to_string(geo.degenCount()) +
        " badIndex=" + std::to_string(geo.badIndexCount()) +
        " nanFound=" + std::string(geo.nanCount() > 0 ? "Y" : "N"));
    log(tag + " modelAABB min=(" + std::to_string(geo.aabbMin().x) + "," + std::to_string(geo.aabbMin().y) + "," + std::to_string(geo.aabbMin().z) + ")" +
        " max=(" + std::to_string(geo.aabbMax().x) + "," + std::to_string(geo.aabbMax().y) + "," + std::to_string(geo.aabbMax().z) + ")");

    if(!geo.isValid()) {
        log(tag + " geometry invalid -> skip shape/body");
        return false;
    }

    // Shape vertices: model space, or model space * gameScale (scale applied once).
    float s = applyScale ? gameScale : 1.0f;
    JPH::VertexList shapeVerts;
    shapeVerts.reserve(geo.vertices().size());
    float smn[3] = { 1e30f, 1e30f, 1e30f };
    float smx[3] = { -1e30f, -1e30f, -1e30f };
    for(const VECTOR& v : geo.vertices()) {
        JPH::Float3 sv(v.x * s, v.y * s, v.z * s);
        shapeVerts.emplace_back(sv);
        smn[0] = std::min(smn[0], sv.x); smx[0] = std::max(smx[0], sv.x);
        smn[1] = std::min(smn[1], sv.y); smx[1] = std::max(smx[1], sv.y);
        smn[2] = std::min(smn[2], sv.z); smx[2] = std::max(smx[2], sv.z);
    }
    log(tag + (applyScale ? " scaledAABB(x" + std::to_string(gameScale) + ")" : " shapeAABB") +
        " min=(" + std::to_string(smn[0]) + "," + std::to_string(smn[1]) + "," + std::to_string(smn[2]) + ")" +
        " max=(" + std::to_string(smx[0]) + "," + std::to_string(smx[1]) + "," + std::to_string(smx[2]) + ")");

    // Indices: flat u32 triangle list -> Jolt IndexedTriangleList.
    JPH::IndexedTriangleList indexList;
    const std::vector<u32>& idx = geo.indices();
    indexList.reserve(idx.size() / 3);
    for(size_t i = 0; i + 2 < idx.size(); i += 3) {
        indexList.emplace_back(JPH::IndexedTriangle(idx[i], idx[i + 1], idx[i + 2], 0));
    }

    JPH::PhysicsMaterialList materialList;
    materialList.push_back(new JPH::PhysicsMaterialSimple("ProbeMeshMaterial", JPH::Color::sGetDistinctColor(0)));
    JPH::MeshShapeSettings shapeSettings(shapeVerts, indexList, materialList);
    JPH::ShapeSettings::ShapeResult result = shapeSettings.Create();
    if(result.HasError()) {
        log(tag + " MeshShape FAIL: " + result.GetError().c_str());
        return false;
    }
    log(tag + " MeshShape created OK");

    JPH::PhysicsSystem* ps = physics::Engine::physicsSystem();
    JPH::BodyCreationSettings bs(result.Get(), JPH::RVec3(0.0, 0.0, 0.0),
                                 JPH::Quat::sIdentity(), JPH::EMotionType::Static,
                                 JPH::ObjectLayer(1));
    JPH::Body* b = ps->GetBodyInterface().CreateBody(bs);
    if(b == nullptr) {
        log(tag + " body create FAIL");
        return false;
    }
    JPH::BodyID bid = b->GetID();
    ps->GetBodyInterface().AddBody(bid, JPH::EActivation::Activate);
    ps->OptimizeBroadPhase();
    log(tag + " body registered bodyID=" + std::to_string((unsigned long)bid.GetIndexAndSequenceNumber()));

    // Downward rays at footprint center + 4 offset points.
    float cx = (smn[0] + smx[0]) * 0.5f;
    float cz = (smn[2] + smx[2]) * 0.5f;
    float dx = (smx[0] - smn[0]) * 0.25f;
    float dz = (smx[2] - smn[2]) * 0.25f;
    float start_y = smx[1] + 5.0f;
    float len = (smx[1] - smn[1]) + 20.0f;
    const float tol = 1e-3f;
    struct Pt { float x, z; };
    Pt pts[5] = { { cx, cz }, { cx - dx, cz - dz }, { cx + dx, cz - dz },
                  { cx - dx, cz + dz }, { cx + dx, cz + dz } };
    unsigned hitCount = 0;
    bool allInRange = true;
    for(int i = 0; i < 5; ++i) {
        JPH::RRayCast r(JPH::RVec3(pts[i].x, start_y, pts[i].z), JPH::Vec3(0.0f, -len, 0.0f));
        JPH::RayCastResult res;
        bool hit = ps->GetNarrowPhaseQuery().CastRay(r, res,
            JPH::BroadPhaseLayerFilter{}, JPH::ObjectLayerFilter{}, JPH::BodyFilter{});
        if(hit) {
            float hy = start_y + res.mFraction * (-len);
            bool inRange = (hy >= smn[1] - tol) && (hy <= smx[1] + tol);
            if(!inRange) allInRange = false;
            hitCount++;
            log(tag + " ray[" + std::to_string(i) + "] hit=Y t=" + std::to_string((float)res.mFraction) +
                " hit_y=" + std::to_string(hy) + " inRange=" + std::string(inRange ? "Y" : "N"));
        } else {
            log(tag + " ray[" + std::to_string(i) + "] hit=N");
        }
    }
    log(tag + "_ray hits=" + std::to_string(hitCount) + "/5 allInRange=" + std::string(allInRange ? "Y" : "N"));

    // Remove the body so the next probe does not interfere.
    ps->GetBodyInterface().RemoveBody(bid);
    ps->GetBodyInterface().DestroyBody(bid);

    return (hitCount >= 1) && allInRange;
}

void RunJoltProbe()
{
    std::ofstream f("jolt_probe_status.txt");
    auto log = [&](const std::string& s) { f << s << "\n"; };

    log("jolt probe begin");

    // Boot the physics engine; ctor performs all Jolt registration/init.
    auto engine = physics::createPhysics();
    if(!engine || !engine->isValid()) {
        log("engine init FAIL");
        return;
    }
    log("engine init OK");

    physics::Engine* eng = physics::Engine::instance();

    // Static terrain box centered at origin. extent ~ (5, 0.5, 5); top near y ~ 0.25..0.5.
    auto box = physics::createRigidBody(shape::Box(float3(5.0f, 0.5f, 5.0f)),
                                        physics::ObjectLayers::NON_MOVING,
                                        physics::MotionType::Static);
    if(!box) {
        log("createRigidBody FAIL");
        return;
    }
    log("static box created bodyID=" + std::to_string(box->bodyID()));
    log("box pos y=" + std::to_string(box->position().y));

    // Rebuild the broad phase so freshly-added static bodies are visible to queries.
    eng->optimize();

    // Diagnostics: confirm body count and that a raw Jolt BodyInterface cast finds it.
    {
        JPH::PhysicsSystem* ps = physics::Engine::physicsSystem();
        log("num_bodies=" + std::to_string((unsigned)ps->GetNumBodies()));
        JPH::RRayCast jr(JPH::RVec3(0.0, 5.0, 0.0), JPH::Vec3(0.0f, -10.0f, 0.0f));
        JPH::RayCastResult jres;
        bool jhit = ps->GetNarrowPhaseQuery().CastRay(jr, jres, JPH::BroadPhaseLayerFilter{}, JPH::ObjectLayerFilter{}, JPH::BodyFilter{});
        log("raw_npq_castray=" + std::string(jhit ? "Y" : "N") + " t=" + std::to_string((float)jres.mFraction));

        // Direct Jolt body (isolates wrapper vs physics-state): static box at origin, own query.
        JPH::BodyCreationSettings bs(new JPH::BoxShape(JPH::Vec3(5.0f, 0.5f, 5.0f)),
                                     JPH::RVec3(0.0, 0.0, 0.0), JPH::Quat::sIdentity(),
                                     JPH::EMotionType::Kinematic, JPH::ObjectLayer(1));
        JPH::Body*       b    = ps->GetBodyInterface().CreateBody(bs);
        JPH::BodyID      bid  = b->GetID();
        ps->GetBodyInterface().AddBody(bid, JPH::EActivation::Activate);
        ps->OptimizeBroadPhase();
        JPH::AABox ab = b->GetWorldSpaceBounds();
        log("box AABB min=(" + std::to_string((float)ab.mMin.GetX()) + "," + std::to_string((float)ab.mMin.GetY()) + "," + std::to_string((float)ab.mMin.GetZ()) + ")" +
            " max=(" + std::to_string((float)ab.mMax.GetX()) + "," + std::to_string((float)ab.mMax.GetY()) + "," + std::to_string((float)ab.mMax.GetZ()) + ")");
        JPH::RayCastResult jres2;
        bool jhit2 = ps->GetNarrowPhaseQuery().CastRay(jr, jres2, JPH::BroadPhaseLayerFilter{}, JPH::ObjectLayerFilter{}, JPH::BodyFilter{});
        log("direct_box_hit=" + std::string(jhit2 ? "Y" : "N") + " t=" + std::to_string((float)jres2.mFraction) +
            " num_bodies2=" + std::to_string((unsigned)ps->GetNumBodies()));

        // Clean up the diagnostic body so it does not shadow later queries.
        ps->GetBodyInterface().RemoveBody(bid);
        ps->GetBodyInterface().DestroyBody(bid);
    }

    // Jolt ray direction encodes direction AND length (max distance). The box top
    // is y=0.5 and the ray origin is y=5, so the direction must be longer than 4.5
    // to actually reach the box. Use length 10.
    const float3 down(0.0f, -10.0f, 0.0f);
    const float3 up(0.0f, 10.0f, 0.0f);

    // hit: straight down from (0, 5, 0) onto the box top.
    physics::RayCastResult r_hit{};
    bool hit1 = eng->castRay(Ray(float3(0.0f, 5.0f, 0.0f), down), r_hit);

    // inside-footprint but offset x=4 (box spans +-5): should still hit.
    physics::RayCastResult r_edge{};
    bool hit2 = eng->castRay(Ray(float3(4.0f, 5.0f, 0.0f), down), r_edge);

    // miss: straight down outside footprint (x = 20).
    physics::RayCastResult r_miss{};
    bool hit3 = eng->castRay(Ray(float3(20.0f, 5.0f, 0.0f), down), r_miss);

    // miss: straight up from above the box.
    physics::RayCastResult r_up{};
    bool hit4 = eng->castRay(Ray(float3(0.0f, 5.0f, 0.0f), up), r_up);

    // t_ is the hit fraction [0,1] along the ray: hit = origin + t_ * dir.
    // Downward hits should land on the box top (y between 0 and 1).
    float hit1_y = 5.0f + r_hit.t_  * down.y;
    float hit2_y = 5.0f + r_edge.t_ * down.y;
    bool hitOK  = hit1 && hit1_y > 0.0f && hit1_y < 1.0f && hit2 && hit2_y > 0.0f && hit2_y < 1.0f;
    bool missOK = !hit3 && !hit4;

    log("down_hit=" + std::string(hit1 ? "Y" : "N") + " t=" + std::to_string(r_hit.t_));
    log("edge_hit=" + std::string(hit2 ? "Y" : "N") + " t=" + std::to_string(r_edge.t_));
    log("x20_miss=" + std::string(hit3 ? "Y" : "N"));
    log("up_miss=" + std::string(hit4 ? "Y" : "N"));

    bool boxPass = hitOK && missOK;
    log(std::string("BOX_COLLISION ") + (boxPass ? "PASS" : "FAIL"));

    // Isolate the moon test: drop the probe box so its top (y=0.5) does not
    // shadow the flat moon plane (y=0) for the center ray.
    box.reset();

    // -----------------------------------------------------------------------
    // Multi-FBX MeshShape generality probe (Phase 3-E2).
    // Each model is probed twice: model-space (Case A) and with the game-side
    // model scale applied once at shape build (Case B). Game-side scales:
    // moon 0.005 (PoyPoy_Ground), Crystal 0.2 (PoyPoy_Crystal), WoodenCrate 10.0
    // (PoyPoy_Crate). Scale is never baked into the FBX extraction, so there is
    // no double application. The box probe above is untouched; each FBX probe
    // removes its own body so the models do not interfere.
    // -----------------------------------------------------------------------
    bool moonA    = ProbeFbxMeshShape("moon",           "data/Game/Models/Terrain/moon.fbx",      0.005f, false, log);
    bool moonB    = ProbeFbxMeshShape("moon_scaled",    "data/Game/Models/Terrain/moon.fbx",      0.005f, true,  log);
    bool crystalA = ProbeFbxMeshShape("crystal",        "data/Game/Models/Object/Crystal.fbx",    0.2f,   false, log);
    bool crystalB = ProbeFbxMeshShape("crystal_scaled", "data/Game/Models/Object/Crystal.fbx",    0.2f,   true,  log);
    bool crateA   = ProbeFbxMeshShape("crate",          "data/Game/Models/Items/WoodenCrate.fbx", 10.0f,  false, log);
    bool crateB   = ProbeFbxMeshShape("crate_scaled",   "data/Game/Models/Items/WoodenCrate.fbx", 10.0f,  true,  log);

    log(std::string("MOON_FBX_COLLISION ")           + (moonA    ? "PASS" : "FAIL"));
    log(std::string("MOON_SCALED_COLLISION ")        + (moonB    ? "PASS" : "FAIL"));
    log(std::string("CRYSTAL_COLLISION ")            + (crystalA ? "PASS" : "FAIL"));
    log(std::string("CRYSTAL_SCALED_COLLISION ")     + (crystalB ? "PASS" : "FAIL"));
    log(std::string("WOODENCRATE_COLLISION ")        + (crateA   ? "PASS" : "FAIL"));
    log(std::string("WOODENCRATE_SCALED_COLLISION ") + (crateB   ? "PASS" : "FAIL"));

    bool pass = boxPass && moonA && moonB && crystalA && crystalB && crateA && crateB;
    log(std::string("JOLT_COLLISION ") + (pass ? "PASS" : "FAIL"));

    log("jolt probe end");
}
