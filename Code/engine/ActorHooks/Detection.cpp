// Actor's detection hooks: what a witness knows, the noise an actor makes.
#include <ActorExtension.h>
#include <References.h>
#include <Misc/ActorKnowledge.h>
#include <Crime.h>
#include <crime/DetectionRules.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>

namespace
{
// ActorKnowledge::SetDetectionState (42704), the detection job's pass: the witness is asked, the target is an argument.
struct SetDetectionState
{
    // A copy never detects this game's player: its owner's game judges that and sends the stealth eye.
    static void On(CopyRef, Actor& aTarget, CrimeEngine::DetectionState& aState) noexcept
    {
        const auto cPass = DetectionRules::CopySees(aTarget.GetExtension()->IsLocalPlayer(), {aState.Level, aState.LineOfSight, aState.Seen, aState.Unk16});
        aState.Level = cPass.Level;
        aState.LineOfSight = cPass.LineOfSight;
        aState.Seen = cPass.Seen;
        aState.Unk16 = cPass.Unk16;
    }
    // This game simulates the witness, so the pass its engine computed is the real one.
    static void On(OwnedRef, Actor&, CrimeEngine::DetectionState&) noexcept {}
};

Hooks::TrampolineOf<42704> RealUpdateDetectionState;

void HookUpdateDetectionState(ActorKnowledge* apThis, CrimeEngine::DetectionState* apState)
{
    auto* pWitness = Cast<Actor>(TESObjectREFR::GetByHandle(apThis->hOwner));
    auto* pTarget = Cast<Actor>(TESObjectREFR::GetByHandle(apThis->hTarget));
    if (apState && pWitness && pTarget)
        pWitness->Ask<SetDetectionState>(*pTarget, *apState);
    RealUpdateDetectionState(apThis, apState);
}

// Actor::SetActionValue (37711): the noise an actor's action makes (a swing, a cast, the player's bump). Whether it
// makes its own:
struct SetActionValue
{
    // A copy's noise is sent by its owner (ActorStateService); its own engine's would overwrite it.
    static bool On(CopyRef) noexcept { return false; }
    // This game simulates the actor, so its engine's noise is the real one.
    static bool On(OwnedRef) noexcept { return true; }
};

Hooks::TrampolineOf<37711> RealSetActionValue;

void HookSetActionValue(Actor* apThis, int32_t aNoise)
{
    if (!apThis->Ask<SetActionValue>())
        return;
    RealSetActionValue(apThis, aNoise);
}

Hooks::Initializer s_actorDetectionHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(42704, RealUpdateDetectionState, HookUpdateDetectionState);
        HOOK_ID(37711, RealSetActionValue, HookSetActionValue);
    });
} // namespace
