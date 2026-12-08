#include <Papyrus/GuestSight.h>

#include <scripts/HostSight.h>
#include <scripts/RoutedCallEvent.h>

#include <Actor.h>
#include <ActorExtension.h>
#include <Misc/BSScript.h>
#include <Misc/GameVM.h>
#include <core/World.h>

#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Actor.h>
#include <Functions/Misc.h>
#include <ScopedSet.h>

namespace GuestSight
{
namespace
{
HostSight s_sight;
thread_local SkyrimVM* t_losPoll = nullptr; // set while 54037 polls the LOS registrations

// On the host, a guest's character: its sight is its own game's camera.
bool IsGuestViewer(Actor* apViewer) noexcept
{
    return apViewer && World::Hosts() && apViewer->GetExtension() && apViewer->GetExtension()->IsOtherPlayer();
}

// The registration being polled for this pair: no answer yet keeps its state, so no event is sent.
bool UnknownInPoll(const SkyrimVM& aVm, uint32_t aViewer, uint32_t aTarget) noexcept
{
    for (uint32_t i = 0; i < aVm.losCount; ++i)
        if (LosRegistration* pEntry = aVm.losRegistrations[i]; pEntry && pEntry->viewer == aViewer && pEntry->target == aTarget)
        {
            const HostSight::Poll cPoll = HostSight::Unknown(pEntry->lastState);
            pEntry->lastState = cPoll.LastState;
            return cPoll.Sees;
        }
    return false;
}

// Actor::HasLineOfSight (53829): every script question about sight, Actor.HasLOS and the LOS registrations' poll (54037).
Hooks::TrampolineOf<53829> RealHasLineOfSight;

bool HookHasLineOfSight(Actor* apThis, TESObjectREFR* apTarget, bool& aUsedActorLos)
{
    if (!apTarget || !IsGuestViewer(apThis))
        return RealHasLineOfSight(apThis, apTarget, aUsedActorLos);
    aUsedActorLos = false;
    const auto cReading = s_sight.Sees(apThis->formID, apTarget->formID, HostSight::Clock::now());
    if (cReading.Ask)
        World::Post(RoutedCallEvent{
            .To = CallTo::kOwner,
            .GuestFormId = apThis->formID,
            .ReplyId = cReading.Ask->ReplyId,
            .Call = {.Class = "Actor", .Function = "HasLOS", .Self = LocalForm{apThis->formID}, .Arguments = {LocalForm{apTarget->formID}}}});
    if (cReading.Sees)
        return *cReading.Sees;
    return t_losPoll && UnknownInPoll(*t_losPoll, apThis->formID, apTarget->formID);
}

// SkyrimVM::UpdateLOSRegistrations (54037), each VM update.
Hooks::TrampolineOf<54037> RealUpdateLosRegistrations;

uint64_t HookUpdateLosRegistrations(SkyrimVM* apThis)
{
    const ScopedSet cPoll(t_losPoll, apThis);
    return RealUpdateLosRegistrations(apThis);
}

// papyrus::Actor::HasLOS (54698, (vm, stackId, self, akOther)): refuses a non-player's sight of a non-actor before 53829.
Hooks::TrampolineOf<54698> RealPapyrusHasLos;

bool HookPapyrusHasLos(BSScript::IVirtualMachine* apVm, uint32_t aStackId, Actor* apSelf, TESObjectREFR* apOther)
{
    if (!apOther || !IsGuestViewer(apSelf))
        return RealPapyrusHasLos(apVm, aStackId, apSelf, apOther);
    bool usedActorLos = false;
    return apSelf->HasLineOfSight(apOther, usedActorLos);
}

// The RegisterForLOS natives' gate (53830, (viewer, target, vm, stackId)): the same refusal.
Hooks::TrampolineOf<53830> RealCanRegisterForLos;

bool HookCanRegisterForLos(Actor* apViewer, TESObjectREFR* apTarget, BSScript::IVirtualMachine* apVm, uint32_t aStackId)
{
    return (apTarget && IsGuestViewer(apViewer)) || RealCanRegisterForLos(apViewer, apTarget, apVm, aStackId);
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(53829, RealHasLineOfSight, HookHasLineOfSight);
    HOOK_ID(54037, RealUpdateLosRegistrations, HookUpdateLosRegistrations);
    HOOK_ID(54698, RealPapyrusHasLos, HookPapyrusHasLos);
    HOOK_ID(53830, RealCanRegisterForLos, HookCanRegisterForLos);
});
} // namespace

bool Answer(uint32_t aReplyId, const LocalValue& acResult) noexcept
{
    const auto* cpSees = std::get_if<bool>(&acResult);
    return s_sight.Answer(aReplyId, cpSees && *cpSees, HostSight::Clock::now());
}
} // namespace GuestSight
