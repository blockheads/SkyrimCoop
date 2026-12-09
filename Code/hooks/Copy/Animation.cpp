// A copy's animation: its death and its get-ups play from its owner's.
#include <Actor.h>
#include <Bridges/AnimationBody.h>
#include <PhysicsCalls.h>
#include <ActorExtension.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <animation/ReplayState.h>
#include <core/World.h>

namespace
{
// KillActorHandler::Handle 42838, on a graph's KillActor event: a copy holds its pose until its owner's death action,
// but one that dies by this clip (UpdateCopyAI runs the kill it queues).
struct KillActorEvent : Hooks::OnCopy<42838>
{
    static bool Hook(void* apThis, CopyRef aCopy)
    {
        ActorExtension* pExtension = ExtensionOf(*aCopy.Get());
        if (!pExtension->DiesByClip.load(std::memory_order_acquire))
            pExtension->PoseHeldUntil.store(World::FrameTick() + ReplayState::cPoseHoldMs, std::memory_order_relaxed);
        return Real(apThis, aCopy.Get());
    }
};

// AIProcess::UpdateKnockState (39896): the timer/stillness chooses a get-up; graph lead-in and get-up still run. A
// copy's owner's GetUpBegin is replayed: an independent choice would play it twice.
struct UpdateKnockState : Hooks::OnCopy<39896>
{
    static void Hook(AIProcess* apProcess, CopyRef aCopy)
    {
        const uint8_t cState = aCopy->actorState.GetKnockState();
        if (!aCopy->IsDead() && (cState == 1 || cState == 3))
            return;
        Real(apProcess, aCopy.Get());
    }
};

// TESObjectREFR::sub_20123 (UpdateAnimationGraphs, our name): an actor's graph update in its animation job
// (RunOneActorAnimationUpdateJob 41453). A copy's replayed action is applied in step with it.
struct UpdateAnimationGraphs : Hooks::OnCopy<20123>
{
    static bool Hook(CopyRef aCopy, float aDelta)
    {
        AnimationBody::RunReplayStep(aCopy.Get());
        if (ReplayState::PoseHeld(World::FrameTick(), ExtensionOf(*aCopy.Get())->PoseHeldUntil.load(std::memory_order_relaxed), aCopy->IsDead()))
        {
            HoldCopyRagdollStill(*aCopy.Get());
            return false;
        }
        return Real(aCopy.Get(), aDelta);
    }
};

Hooks::Initializer s_copyAnimationHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<KillActorEvent>();
    Hooks::Install<UpdateKnockState>();
    Hooks::Install<UpdateAnimationGraphs>();
});
} // namespace
