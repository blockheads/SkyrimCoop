#include <Actor.h>
#include <Camera/PlayerCamera.h>
#include <CriticalStage.h>
#include <death/CriticalStageRules.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <core/MainLoopTasks.h>
#include <NetImmerse/NiAVObject.h>
#include <PlayerCharacter.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Misc.h>

namespace
{
// This game's player died to an ash or goo end: its third-person root kept hidden until it lives again.
std::atomic_bool s_ashDead{false};

// On the main thread, or where 40476 runs inline: the camera's writes to the same flags.
void KeepBodyHidden(PlayerCharacter& aPlayer) noexcept
{
    if (!CriticalStage::KeepsBodyHidden(s_ashDead.load(), aPlayer.IsDead()))
    {
        s_ashDead.store(false);
        return;
    }
    if (NiAVObject* pBody = aPlayer.Get3D1(false))
        pBody->flags |= NiAVObject::kHidden;
}

// PlayerCharacter::ShowFirstPersonRoot (40476): the camera's switch of the two roots' kHidden.
struct ShowFirstPersonRoot : Hooks::Detour<40476>
{
    static void Hook(PlayerCharacter* apPlayer, bool aFirstPerson)
    {
        Real(apPlayer, aFirstPerson);
        ENGINE_FUNCTION(s_shouldUseTaskQueue, 39033);
        // Off the main thread it was queued: the task calls in again.
        if (apPlayer && !s_shouldUseTaskQueue.Get()())
            KeepBodyHidden(*apPlayer);
    }

    // Skyrim's own roots, past this hook: the player's body shown again (CriticalStage::ShowPlayerBody).
    static void Plain(PlayerCharacter* apPlayer, bool aFirstPerson)
    {
        Real(apPlayer, aFirstPerson);
    }
};

// Actor::SetCriticalStage (37615): the Papyrus native's and the console's; the ash pile scripts reach it on death.
struct SetCriticalStage : Hooks::Detour<37615>
{
    static void Hook(Actor* apActor, uint32_t aStage)
    {
        const bool cPlayer = apActor == PlayerCharacter::Get();
        if (!CriticalStage::Takes(cPlayer, aStage))
        {
            spdlog::info("CriticalStage: this game's player keeps its body (stage {} refused)", aStage);
            // Papyrus calls in on a VM thread: hidden from the frame's start.
            if (CriticalStage::HidesBody(cPlayer, apActor->IsDead(), aStage) && !s_ashDead.exchange(true))
                MainLoopTasks::Queue([] {
                    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
                        KeepBodyHidden(*pPlayer);
                });
            return;
        }
        Real(apActor, aStage);
    }
};

// Papyrus Actor.AttachAshPile (54655): queues the functor that places the pile at the actor.
struct AttachAshPile : Hooks::Detour<54655>
{
    static void Hook(void* apVm, uint32_t aStackId, Actor* apActor, TESForm* apPile)
    {
        if (!CriticalStage::TakesAshPile(apActor && apActor == PlayerCharacter::Get()))
        {
            spdlog::info("CriticalStage: this game's player leaves no ash pile");
            return;
        }
        Real(apVm, aStackId, apActor, apPile);
    }
};

Hooks::Initializer s_criticalStageHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<SetCriticalStage>();
    Hooks::Install<AttachAshPile>();
    Hooks::Install<ShowFirstPersonRoot>();
});
} // namespace

void CriticalStage::ShowPlayerBody() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    PlayerCamera* pCamera = PlayerCamera::Get();
    // The roots as the camera has them (40476 queues itself off the main thread).
    if (s_ashDead.exchange(false) && pPlayer && pCamera)
        ::ShowFirstPersonRoot::Plain(pPlayer, pCamera->IsFirstPerson());
}
