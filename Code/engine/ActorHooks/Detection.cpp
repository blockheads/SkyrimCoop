// Actor's detection hooks: what a witness knows, the noise an actor makes.
#include <animation/ActorStateRules.h>
#include <References.h>
#include <Misc/ActorKnowledge.h>
#include <Crime.h>
#include <crime/DetectionRules.h>
#include <HookSwitch.h>

// ActorKnowledge::SetDetectionState (42704), the detection job's pass: a copy sees our player unseen (its eye is the host's).

static Hooks::Trampoline<void(ActorKnowledge*, CrimeEngine::DetectionState*)> RealUpdateDetectionState;

void HookUpdateDetectionState(ActorKnowledge* apThis, CrimeEngine::DetectionState* apState)
{
    auto* pWitness = Cast<Actor>(TESObjectREFR::GetByHandle(apThis->hOwner));
    auto* pTarget = Cast<Actor>(TESObjectREFR::GetByHandle(apThis->hTarget));
    if (apState && pWitness && pTarget)
    {
        const auto cPass = DetectionRules::Installed(pWitness->GetExtension()->IsCopy(), pTarget->GetExtension()->IsLocalPlayer(),
                                                     {apState->Level, apState->LineOfSight, apState->Seen, apState->Unk16});
        apState->Level = cPass.Level;
        apState->LineOfSight = cPass.LineOfSight;
        apState->Seen = cPass.Seen;
        apState->Unk16 = cPass.Unk16;
    }
    RealUpdateDetectionState(apThis, apState);
}

// Actor::SetActionValue (37711): the noise an actor's action makes (a swing, a cast, the player's bump). A copy's is its
// owner's, from its record (ActorStateService), not its own engine's.

static Hooks::Trampoline<void(Actor*, int32_t)> RealSetActionValue;

void HookSetActionValue(Actor* apThis, int32_t aNoise)
{
    if (!ActorStateRules::MakesOwnNoise(apThis->GetExtension()->IsCopy()))
        return;
    RealSetActionValue(apThis, aNoise);
}

static Hooks::Initializer s_actorDetectionHooks(
    []()
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(42704, RealUpdateDetectionState, HookUpdateDetectionState);
        HOOK_ID(37711, RealSetActionValue, HookSetActionValue);
    });
