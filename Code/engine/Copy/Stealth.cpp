// A copy's stealth: what it detects and the noise it makes come from its owner's game.
#include <References.h>
#include <Misc/ActorKnowledge.h>
#include <Crime.h>
#include <crime/DetectionRules.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <PlayerCharacter.h>
#include <ActorExtension.h>

namespace
{
// ActorKnowledge::SetDetectionState (42704), the detection job's pass. A copy never detects this game's player: its
// owner's game judges that and sends the stealth eye. The witness is not an argument, so the hook makes its token.
struct SetDetectionState : Hooks::Detour<42704>
{
    static void Hook(ActorKnowledge* apThis, CrimeEngine::DetectionState* apState)
    {
        auto* pTarget = Cast<Actor>(TESObjectREFR::GetByHandle(apThis->hTarget));
        const auto cWitness = SideOf(Cast<Actor>(TESObjectREFR::GetByHandle(apThis->hOwner)));
        if (apState && pTarget && cWitness && std::holds_alternative<CopyRef>(*cWitness))
        {
            auto& state = *apState;
            const auto cPass = DetectionRules::CopySees(ExtensionOf(*pTarget)->IsLocalPlayer(), {state.Level, state.LineOfSight, state.Seen, state.Unk16});
            state.Level = cPass.Level;
            state.LineOfSight = cPass.LineOfSight;
            state.Seen = cPass.Seen;
            state.Unk16 = cPass.Unk16;
        }
        Real(apThis, apState);
    }
};

// Actor::SetActionValue (37711): the noise of an action (a swing, a cast). A copy's is sent by its owner
// (ActorStateService); its own engine's would overwrite it.
struct SetActionValue : Hooks::OnCopy<37711>
{
    static void Hook(CopyRef, int32_t) {}
};

Hooks::Initializer s_copyStealthHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SetDetectionState>();
        Hooks::Install<SetActionValue>();
    });
} // namespace
