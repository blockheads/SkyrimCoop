// Actor's mount hooks: getting on, riding along, getting off.
#include <References.h>
#include <Forms/TESNPC.h>
#include <Misc/BSString.h>
#include <RefrInteraction.h>

#include <mounts/MountEvent.h>
#include <mounts/DismountEvent.h>
#include <mounts/BoardEvent.h>

#include <TES.h>
#include <core/World.h>
#include <world/ActivatePrompts.h>
#include <ExtraData/ExtraDataList.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <ActorExtension.h>


namespace
{
// A ride started (37905): true for the mount package; false for a refusal (CanRide 38706) and for the low-process
// at-once attach (40345, 41532), which the rider's ExtraInteraction shows. A refused try reserves no horse. A copy's
// ride is its owner's to tell.
struct InitiateMountPackage : Hooks::OnOwned<37905>
{
    static bool Hook(OwnedRef aOwned, Actor* apMount)
    {
        const bool cStarted = Real(aOwned.Get(), apMount);
        if (apMount && (cStarted || aOwned->extraData.Contains(ExtraDataType::Interaction)))
            World::Post(MountEvent(aOwned->formID, apMount->formID));
        return cStarted;
    }
};

// Every ride ends here (RefrInteraction::Detach 41539): the dismount clip's end, StopRiding, jail, a fine, a load.
struct DetachInteraction : Hooks::Detour<41539>
{
    static uint64_t Hook(RefrInteraction* apThis, bool aUnk)
    {
        auto* pRider = apThis ? Cast<Actor>(TESObjectREFR::GetByHandle(apThis->actorHandle)) : nullptr;
        const auto* cpMount = apThis ? TESObjectREFR::GetByHandle(apThis->targetHandle) : nullptr;
        const uint32_t cMountId = cpMount ? cpMount->formID : 0;
        const uint64_t cResult = Real(apThis, aUnk);
        if (pRider)
            World::Post(DismountEvent{pRider->formID, cMountId, !ExtensionOf(*pRider)->IsLocal()});
        return cResult;
    }
};

// A horse a party player drives: our player may board it (CharacterService::OnBoardEvent).
bool OffersBoarding(const Actor* apMount) noexcept
{
    const auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !apMount || !apMount->IsMount() || apMount->IsDead() || pPlayer->extraData.Contains(ExtraDataType::Interaction))
        return false;
    const RefrInteraction* pLink = apMount->GetOwnInteraction();
    auto* pRider = pLink ? Cast<Actor>(TESObjectREFR::GetByHandle(pLink->actorHandle)) : nullptr;
    return pRider && pRider != pPlayer && ExtensionOf(*pRider)->IsOtherPlayer();
}

// The crosshair's prompt (TESNPC::GetActivateText 24716; false: none, UpdateCrosshairs 40621): none over another
// player's character, but Disrespect over its dead body (a hold drags it). A horse offers Ride only when CanRide (38706) passes, which refuses a ridden one; a horse a party
// player drives offers it too.
struct GetActivateText : Hooks::Detour<24716>
{
    static bool Hook(TESNPC* apThis, TESObjectREFR* apTarget, BSString* apText)
    {
        if (auto* pActor = Cast<Actor>(apTarget); pActor && !ActivatePrompts::Offered(ExtensionOf(*pActor)->IsOtherPlayer()))
        {
            if (!apText || !ActivatePrompts::OffersDisrespect(true, pActor->IsDead()))
                return false;
            apText->Set(std::format("{}\n{}", ActivatePrompts::kDeadPlayer, pActor->GetDisplayFullName()).c_str());
            return true;
        }
        if (Real(apThis, apTarget, apText))
            return true;
        auto* pMount = Cast<Actor>(apTarget);
        if (!apText || !OffersBoarding(pMount))
            return false;
        POINTER_SKYRIMSE(Setting, s_ride, 377833); // gGameSetting_sRide
        const char* cpRide = reinterpret_cast<const char*>(s_ride.Get()->data); // a string setting's text
        const std::string cText = std::format("{}\n{}", cpRide ? cpRide : "Ride", pMount->GetDisplayFullName());
        apText->Set(cText.c_str());
        return true;
    }
};

// A character activating a mount (37864): ridden by another, nothing; our player's may board it as a passenger.
struct ActivateMount : Hooks::Detour<37864>
{
    static void Hook(Actor* apThis, TESObjectREFR* apTarget, int32_t aUnk1, int32_t aUnk2, uint8_t aUnk3)
    {
        Real(apThis, apTarget, aUnk1, aUnk2, aUnk3);
        auto* pMount = Cast<Actor>(apTarget);
        if (!apThis || apThis != PlayerCharacter::Get() || !pMount || !pMount->IsMount())
            return;
        if (OffersBoarding(pMount))
        {
            World::Post(BoardEvent{apThis->formID, pMount->formID});
            return;
        }
        const RefrInteraction* pLink = pMount->GetOwnInteraction();
        spdlog::info("Activated mount {:X}: no boarding (our player riding {}, its slot {}, its rider {:X})", pMount->formID,
                     apThis->extraData.Contains(ExtraDataType::Interaction), pLink != nullptr,
                     pLink ? pLink->actorHandle : 0u);
    }
};

Hooks::Initializer s_actorMountHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<InitiateMountPackage>();
        Hooks::Install<DetachInteraction>();
        Hooks::Install<ActivateMount>();
        Hooks::Install<GetActivateText>();
    });
} // namespace
