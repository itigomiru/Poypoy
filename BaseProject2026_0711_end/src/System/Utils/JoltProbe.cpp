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

#include <Jolt/Jolt.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseQuery.h>
#include <Jolt/Geometry/AABox.h>

#include <fstream>
#include <string>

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
        JPH::RRayCast jr(JPH::RVec3(0.0, 5.0, 0.0), JPH::Vec3(0.0f, -1.0f, 0.0f));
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
    }

    // hit: straight down from (0, 5, 0) onto the box top.
    physics::RayCastResult r_hit{};
    bool hit1 = eng->castRay(Ray(float3(0.0f, 5.0f, 0.0f), float3(0.0f, -1.0f, 0.0f)), r_hit);

    // inside-footprint but offset x=4 (box spans +-5): should still hit.
    physics::RayCastResult r_edge{};
    bool hit2 = eng->castRay(Ray(float3(4.0f, 5.0f, 0.0f), float3(0.0f, -1.0f, 0.0f)), r_edge);

    // miss: straight down outside footprint (x = 20).
    physics::RayCastResult r_miss{};
    bool hit3 = eng->castRay(Ray(float3(20.0f, 5.0f, 0.0f), float3(0.0f, -1.0f, 0.0f)), r_miss);

    // miss: straight up from above the box.
    physics::RayCastResult r_up{};
    bool hit4 = eng->castRay(Ray(float3(0.0f, 5.0f, 0.0f), float3(0.0f, 1.0f, 0.0f)), r_up);

    // downward hit expected to land on top (y between 0 and 1) -> t in (4.0, 5.0).
    bool hitOK  = hit1 && (r_hit.t_ > 4.0f && r_hit.t_ < 5.0f) && hit2 && (r_edge.t_ > 4.0f && r_edge.t_ < 5.0f);
    bool missOK = !hit3 && !hit4;

    log("down_hit=" + std::string(hit1 ? "Y" : "N") + " t=" + std::to_string(r_hit.t_));
    log("edge_hit=" + std::string(hit2 ? "Y" : "N") + " t=" + std::to_string(r_edge.t_));
    log("x20_miss=" + std::string(hit3 ? "Y" : "N"));
    log("up_miss=" + std::string(hit4 ? "Y" : "N"));

    bool pass = hitOK && missOK;
    log(std::string("JOLT_COLLISION ") + (pass ? "PASS" : "FAIL"));

    log("jolt probe end");
}
