#include <StealthEye.h>

#include <Actor.h>
#include <Combat/CombatManager.h>
#include <Crime.h>
#include <ActorExtension.h>
#include <TES.h>
#include <PlayerCharacter.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>

namespace
{
std::mutex s_lock;
std::optional<DetectionRules::EyeReading> s_held;

std::optional<DetectionRules::EyeReading> HeldFor(const Actor* apTarget) noexcept
{
    if (!apTarget || apTarget != PlayerCharacter::Get())
        return std::nullopt;
    std::scoped_lock lock(s_lock);
    return s_held;
}

// ProcessLists::RequestHighestDetectionLevelAgainstActor (41408; int32 in eax, 40593 tests all of it, CommonLib says
// int16): the eye, lockpicking, alarms, a stolen item's owner. On a guest its player's answer is the host's NPCs'.
struct Highest : Hooks::Detour<41408>
{
    static int32_t Hook(ProcessLists* apThis, Actor* apTarget, uint32_t& aSeeing)
    {
        if (const auto cHeld = HeldFor(apTarget))
        {
            aSeeing = cHeld->Seeing;
            return cHeld->Level;
        }
        return Real(apThis, apTarget, aSeeing);
    }
};

// CombatManager's lowest stealth points of an actor over its combat groups (46877): the eye in combat (40593).
struct LowestStealth : Hooks::Detour<46877>
{
    static float Hook(CombatManager* apManager, Actor* apActor)
    {
        if (const auto cHeld = HeldFor(apActor))
            return cHeld->Stealth;
        return Real(apManager, apActor);
    }

    // Skyrim's own lowest stealth, past this hook (StealthEye's reading).
    static float Plain(CombatManager* apManager, Actor* apActor)
    {
        return Real(apManager, apActor);
    }
};

Hooks::Initializer s_stealthEyeHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<Highest>();
    Hooks::Install<LowestStealth>();
});
} // namespace

namespace StealthEye
{
DetectionRules::EyeReading Read(Actor& aTarget) noexcept
{
    // 41408's walk for aTarget with the exclusions it applies to the real player only (0x1407863FE).
    ENGINE_FUNCTION(s_freshState, 37758); // Actor__GetFreshDetectionStateOf, priority 3 as 41408
    DetectionRules::EyeReading reading;
    const auto& cHandles = ProcessLists::Get()->highActorHandleArray;
    for (uint32_t i = 0; i < cHandles.length; ++i)
    {
        auto* pWitness = Cast<Actor>(TESObjectREFR::GetByHandle(cHandles[i]));
        if (!pWitness || pWitness == &aTarget || pWitness->IsDead() || !pWitness->currentProcess || !(pWitness->flags1 & Actor::kProcessMe))
            continue;
        if (!DetectionRules::CountsOnEye((pWitness->flags2 & Actor::kDoNotShowOnStealthMeter) != 0, (pWitness->flags1 & Actor::kPlayerTeammate) != 0,
                                         pWitness->GetCommandingActor() == &aTarget, pWitness->GetExtension()->IsCopy()))
            continue;
        if (const auto* pState = s_freshState.Get()(pWitness, &aTarget, 3))
        {
            reading.Level = std::max(reading.Level, pState->Level);
            reading.Seeing += pState->Seen;
        }
    }
    if (CombatManager* pManager = CombatManager::Get())
        reading.Stealth = ::LowestStealth::Plain(pManager, &aTarget);
    return reading;
}

void Hold(const std::optional<DetectionRules::EyeReading>& acReading) noexcept
{
    std::scoped_lock lock(s_lock);
    s_held = acReading;
}
} // namespace StealthEye
