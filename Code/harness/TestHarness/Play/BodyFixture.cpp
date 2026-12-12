#include <AI/AIProcess.h>
#include <Functions/Actor.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Interface/UI.h>
#include <Main.h>
#include <Misc/MiddleProcess.h>
#include <NetImmerse/NiNode.h>
#include <Play/Runtime.h>
#include <RTTI.h>
#include <TestHarness/Play/BodyControl.h>
#include <TestHarness/Play/BodyReads.h>
#include <adapters/Actors/Reference.h>

namespace TestHarness
{
namespace Bodies
{
TESObjectREFR* Reference(uint32_t aForm)
{
    auto* ref = aForm ? Cast<TESObjectREFR>(TESForm::GetById(aForm)) : nullptr;
    return ref && !ref->IsDeleted() ? ref : nullptr;
}

bhkCharacterController* Controller(const Actor& aActor)
{
    const auto* process = aActor.currentProcess;
    return process && process->middleProcess ? process->middleProcess->charController : nullptr;
}
} // namespace Bodies

namespace
{
using Bodies::Error;
using Bodies::Json;
using Capsule = bhkCharacterController;
constexpr uint32_t kStill = Capsule::kNotPushable | Capsule::kNoCharacterCollisions;
constexpr uint32_t kHits = Capsule::kRecordHits | Capsule::kHitDamage;

struct Settings
{
    const Actor* actor;
    uint32_t form;
    bool processing;
    bool restrained;
    const Capsule* controller{};
    uint32_t flags{};
};
FrozenActors<Settings> s_frozen;
FrameStepper s_clock;
bool s_loaded{};

bool Restrained(const Actor& aActor)
{
    return ActorState::LifeStateOf(aActor.actorState.flags1) == ActorState::kLifeRestrained;
}

bool Dying(const Actor& aActor)
{
    return ActorState::LifeStateOf(aActor.actorState.flags1) == ActorState::kLifeDying || aActor.IsDead();
}

void Restore(uint32_t aHandle, const Settings& aBefore)
{
    const Coop::Native::Reference ref(aHandle, aBefore.actor, aBefore.form);
    auto* actor = ref.Get();
    if (!actor)
        return;
    if (auto* controller = Bodies::Controller(*actor); controller && controller == aBefore.controller)
        controller->flags = (controller->flags & ~(kStill | kHits)) | (aBefore.flags & (kStill | kHits));
    if (aBefore.processing || Dying(*actor))
        actor->flags1 |= Actor::kProcessMe;
    // A death has already replaced the restrained life state.
    if (!aBefore.restrained && Restrained(*actor))
    {
        ENGINE_FUNCTION(restrain, 37488);
        restrain(actor, false);
    }
}

Json Freeze(Actor& aActor, bool aFrozen)
{
    if (&aActor == PlayerCharacter::Get())
        return Error("cannot freeze the local player");
    const auto handle = aActor.GetHandle().handle.iBits;
    if (!handle || handle == *TESObjectREFR::GetNullHandle())
        return Error("no actor handle");
    if (!aFrozen)
        return {{"ok", true}, {"restored", s_frozen.Thaw(handle, Restore)}};
    if (Dying(aActor))
        return Error("cannot freeze a dying or dead actor");

    auto& before = s_frozen.Remember(handle, {&aActor, aActor.formID, (aActor.flags1 & Actor::kProcessMe) != 0, Restrained(aActor)});
    if (aActor.currentProcess)
    {
        ENGINE_FUNCTION(leaveFurniture, 38697);
        ENGINE_FUNCTION(stop, 37818);
        leaveFurniture(&aActor, true);
        stop(&aActor);
    }
    aActor.flags1 &= ~Actor::kProcessMe;
    if (!Restrained(aActor))
    {
        ENGINE_FUNCTION(restrain, 37488);
        restrain(&aActor, true);
    }
    // stage_host_npc freezes before the move, then again once the capsule exists.
    if (auto* controller = Bodies::Controller(aActor))
    {
        if (controller != before.controller)
        {
            before.controller = controller;
            before.flags = controller->flags;
        }
        controller->flags = (controller->flags | kStill) & ~kHits;
        alignas(16) const float still[4]{};
        controller->SetLinearVelocityImpl(still);
    }
    return {{"ok", true}};
}

Json Clock(std::string_view aCommand, const Json& aRequest)
{
    auto* main = Main::Get();
    if (!main)
        return Error("no Main");
    if (aCommand == "world_freeze")
    {
        const bool freeze = aRequest.value("frozen", true);
        if (!s_clock.Frozen() && main->freezeTime)
            return Error("the engine already froze the world");
        s_clock.Freeze(freeze);
        main->freezeTime = freeze;
    }
    if (aCommand == "step")
    {
        if (!s_clock.Frozen())
            return Error("world_freeze first");
        if (!s_clock.Step(aRequest.contains("frames") ? Bodies::Number(aRequest["frames"]) : 1))
            return Error("invalid step count");
        main->freezeTime = false;
    }
    return {{"ok", true}, {"frozen", s_clock.Frozen()}, {"steps_left", s_clock.StepsLeft()}, {"world_frames", s_clock.WorldFrames()}};
}

Json Push(const Json& aRequest, bool aWake)
{
    const auto velocity = aWake ? std::optional{Bodies::Point{}} : Bodies::ReadPoint(aRequest.at("velocity"));
    if (!velocity)
        return Error("velocity must contain three coordinates");
    auto* ref = Bodies::Reference(Bodies::Number(aRequest.at(aWake ? "ref" : "target")));
    auto* node = ref && !Cast<Actor>(ref) ? ref->GetNiNode() : nullptr;
    if (!node)
        return Error("no loaded prop");
    const auto& [x, y, z] = *velocity;
    size_t moved = 0;
    for (auto* part : RigidBodiesOf(*node))
    {
        const auto* body = part ? part->referencedObject : nullptr;
        if (!body || body->motionType == hkpRigidBody::kFixed)
            continue;
        if (body->IsDynamic() && SteerBody(*part, {x, y, z}, {}))
            ++moved;
        if (!aWake)
            break;
    }
    if (!moved)
        return Error("no dynamic body in the world");
    return {{"ok", true}, {"moved", moved}};
}
} // namespace

std::optional<Bodies::Json> BodyFixture(std::string_view aCommand, const Json& aRequest)
{
    try
    {
        if (aCommand == "world_freeze" || aCommand == "world_clock" || aCommand == "step")
            return Clock(aCommand, aRequest);
        if (aCommand == "freeze" || aCommand == "controller" || aCommand == "ragdoll" || aCommand == "skeleton" ||
            aCommand == "ragdoll_contacts")
        {
            auto* actor = Cast<Actor>(Bodies::Reference(Bodies::Number(aRequest.at("actor"))));
            if (!actor)
                return Error("no such actor");
            return aCommand == "freeze" ? Freeze(*actor, aRequest.value("frozen", true)) : Bodies::Inspect(aCommand, *actor);
        }
        if (aCommand == "wake" || aCommand == "body_velocity")
            return Push(aRequest, aCommand == "wake");
        if (aCommand == "body_trace")
            return Bodies::Trace(aRequest);
        if (aCommand == "jitter")
            return Bodies::Jitter(aRequest);
        if (aCommand == "ray" || aCommand == "surroundings" || aCommand == "terrain" || aCommand == "terrain_result")
            return Bodies::Terrain(aCommand, aRequest);
    }
    catch (const Json::exception&)
    {
        return Error("missing or invalid physics command argument");
    }
    return {};
}

void PollBodyFixture(const Coop::Motion* apMotion)
{
    if (!Coop::Runtime::Ready())
    {
        if (s_loaded)
        {
            // Travel can leave us without a player model. Keep the before/after motion samples.
            if (auto* main = Main::Get(); s_clock.Frozen() && main)
                main->freezeTime = false;
            s_clock.Freeze(false);
            s_frozen.Stop(Restore);
            Bodies::StopTerrain();
            s_loaded = false;
        }
        return;
    }
    s_loaded = true;
    if (auto* main = Main::Get())
    {
        const auto* ui = UI::Get();
        const bool freeze = s_clock.Poll(!main->freezeTime && !(ui && ui->numPausesGame));
        if (s_clock.Frozen())
            main->freezeTime = freeze;
    }
    s_frozen.Poll([](uint32_t aHandle, const Settings& aBefore) {
        using Life = FrozenActors<Settings>::Life;
        const Coop::Native::Reference ref(aHandle, aBefore.actor, aBefore.form);
        if (!ref.Get())
            return Life::Gone;
        return Dying(*ref.Get()) ? Life::Dead : Life::Alive;
    }, Restore);
    Bodies::PollTrace(apMotion);
    Bodies::PollJitter(apMotion);
    Bodies::PollTerrain();
}

void StopBodyFixture()
{
    if (auto* main = Main::Get(); s_clock.Frozen() && main)
        main->freezeTime = false;
    s_clock.Freeze(false);
    s_frozen.Stop(Restore);
    Bodies::StopTrace();
    Bodies::StopJitter();
    Bodies::StopTerrain();
    s_loaded = false;
}
} // namespace TestHarness
