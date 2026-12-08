#include <Actor.h>
#include <Camera/PlayerCamera.h>
#include <CriticalStage.h>
#include <CriticalStageRules.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <core/MainLoopTasks.h>
#include <NetImmerse/NiAVObject.h>
#include <PlayerCharacter.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Misc.h>

// Actor::SetCriticalStage (37615): the Papyrus native's and the console's; the ash pile scripts reach it on death.
namespace
{
Hooks::TrampolineOf<37615> RealSetCriticalStage;
} // namespace

// PlayerCharacter::ShowFirstPersonRoot (40476): the camera's switch of the two roots' kHidden.
namespace
{
Hooks::TrampolineOf<40476> RealShowFirstPersonRoot;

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

void HookShowFirstPersonRoot(PlayerCharacter* apPlayer, bool aFirstPerson)
{
    RealShowFirstPersonRoot(apPlayer, aFirstPerson);
    ENGINE_FUNCTION(s_shouldUseTaskQueue, 39033);
    // Off the main thread it was queued: the task calls in again.
    if (apPlayer && !s_shouldUseTaskQueue.Get()())
        KeepBodyHidden(*apPlayer);
}
} // namespace

void CriticalStage::ShowPlayerBody() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    PlayerCamera* pCamera = PlayerCamera::Get();
    // The roots as the camera has them (40476 queues itself off the main thread).
    if (s_ashDead.exchange(false) && pPlayer && pCamera)
        RealShowFirstPersonRoot(pPlayer, pCamera->IsFirstPerson());
}

namespace
{
void HookSetCriticalStage(Actor* apActor, uint32_t aStage)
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
    RealSetCriticalStage(apActor, aStage);
}
} // namespace

// Papyrus Actor.AttachAshPile (54655): queues the functor that places the pile at the actor.
namespace
{
Hooks::TrampolineOf<54655> RealAttachAshPile;

void HookAttachAshPile(void* apVm, uint32_t aStackId, Actor* apActor, TESForm* apPile)
{
    if (!CriticalStage::TakesAshPile(apActor && apActor == PlayerCharacter::Get()))
    {
        spdlog::info("CriticalStage: this game's player leaves no ash pile");
        return;
    }
    RealAttachAshPile(apVm, aStackId, apActor, apPile);
}

Hooks::Initializer s_criticalStageHooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(37615, RealSetCriticalStage, HookSetCriticalStage);
    HOOK_ID(54655, RealAttachAshPile, HookAttachAshPile);
    HOOK_ID(40476, RealShowFirstPersonRoot, HookShowFirstPersonRoot);
});
} // namespace
