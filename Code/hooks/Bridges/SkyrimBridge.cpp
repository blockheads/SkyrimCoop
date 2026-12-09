// SkyrimBridge: who an actor is (IActorIdentity).
#include "SkyrimBridgeInternal.h"
#include <DynamicPersistence.h>
#include <Functions/References.h>
#include <DeathCalls.h>
#include <ActorStateCalls.h>
#include <WorldCalls.h>
#include <ItemCalls.h>
#include <CharacterCalls.h>
#include <ActorExtension.h>

bool SkyrimBridge::ActorExists(uint32_t aFormId) const noexcept
{
    return GetActor(aFormId) != nullptr;
}

bool SkyrimBridge::IsActorDead(uint32_t aFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
        return pActor->IsDead();
    return false;
}

bool SkyrimBridge::IsPlayerSummon(uint32_t aFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
        return pActor->IsPlayerSummon();
    return false;
}

bool SkyrimBridge::IsOtherPlayer(uint32_t aFormId) const noexcept
{
    const ActorExtension* pExt = GetExtension(aFormId);
    return pExt && pExt->IsOtherPlayer();
}

void SkyrimBridge::SetActorCopy(uint32_t aFormId, bool aCopy) noexcept
{
    BridgeTrail::Record("SetActorCopy", aFormId, static_cast<uint32_t>(aCopy));
    if (ActorExtension* pExt = GetExtension(aFormId))
    {
        const bool cReleased = pExt->IsCopy() && !aCopy;
        pExt->SetCopy(aCopy);
        if (!aCopy)
            pExt->ClaimedIn.store(GuestNpcs::Session()); // this game's own from now: not held (GuestNpcs)
        GuestScripts::SetGuest(aFormId, pExt->IsOtherPlayer()); // GuestScripts' list follows the flags
        if (Actor* pActor = GetActor(aFormId))
        {
            if (cReleased)
                ActorStateCalls::EndReleasedCopyPackage(*pActor);
            if (cReleased && ActorStateRules::HoldsOwnersNoise(pActor->fTimerOnAction))
            {
                pActor->iActionValue = 0;
                pActor->fTimerOnAction = 0.f;
            }
            CharacterCalls::ApplyHeld3D(*pActor); // a copy or claimed: its refused 3D loads
        }
    }
}

void SkyrimBridge::SetActorPlayer(uint32_t aFormId, bool aPlayer) noexcept
{
    BridgeTrail::Record("SetActorPlayer", aFormId, static_cast<uint32_t>(aPlayer));
    if (ActorExtension* pExt = GetExtension(aFormId))
    {
        pExt->SetPlayer(aPlayer);
        GuestScripts::SetGuest(aFormId, pExt->IsOtherPlayer()); // GuestScripts' list follows the flags
    }
}

uint32_t SkyrimBridge::GetCommandingActor(uint32_t aFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
    {
        auto owner = pActor->GetCommandingActor();
        return owner ? owner->formID : 0;
    }
    return 0;
}

bool SkyrimBridge::SetActorPersistent(uint32_t aFormId, bool aPersistent) noexcept
{
    BridgeTrail::Record("SetActorPersistent", aFormId, aPersistent);
    if (Actor* pActor = GetActor(aFormId))
    {
        const bool cWasPersistent = (pActor->formFlags & TESForm::PERSISTENT) != 0;
        // 19597 updates the flag and the world's persistent-cell membership together.
        if (cWasPersistent != aPersistent)
        {
            ENGINE_FUNCTION(s_setPersistent, 19597);
            s_setPersistent(pActor, aPersistent);
        }
        return cWasPersistent;
    }
    return false;
}

bool SkyrimBridge::KeepActor(uint32_t aFormId, bool aKeep) noexcept
{
    BridgeTrail::Record("KeepActor", aFormId, aKeep);
    Actor* pActor = GetActor(aFormId);
    BGSDynamicPersistenceManager* pManager = BGSDynamicPersistenceManager::Get();
    if (!pActor || !pManager)
        return false;
    // The reference is its own owner in its ExtraPromotedRef (a form no quest or script is expected to promote with).
    if (!aKeep)
        return pManager->Demote(pActor, pActor);
    pManager->Promote(pActor, pActor); // 15330 refuses a reference whose vfunc 0x238 says no: no owners on it then
    return pActor->extraData.Contains(ExtraDataType::PromotedRef);
}

void SkyrimBridge::KillActor(const CopyActor& acCopy) noexcept
{
    BridgeTrail::Record("KillActor", acCopy.FormId());
    if (Actor* pActor = GetActor(acCopy.FormId()))
        DeathCalls::Kill(*pActor);
}

void SkyrimBridge::RespawnActor(const CopyActor& acCopy) noexcept
{
    BridgeTrail::Record("RespawnActor", acCopy.FormId());
    if (Actor* pActor = GetActor(acCopy.FormId()))
        pActor->Respawn();
}

void SkyrimBridge::ResurrectActor(const CopyActor& acCopy) noexcept
{
    BridgeTrail::Record("ResurrectActor", acCopy.FormId());
    if (Actor* pActor = GetActor(acCopy.FormId()))
        pActor->Resurrect(false);
}

void SkyrimBridge::ReanimateActor(const CopyActor& acCopy) noexcept
{
    BridgeTrail::Record("ReanimateActor", acCopy.FormId());
    if (Actor* pActor = GetActor(acCopy.FormId()); pActor && pActor->IsDead())
        pActor->Reanimate();
}

void SkyrimBridge::ResumeActorAnimation(const CopyActor& acCopy) noexcept
{
    const Actor* pActor = GetActor(acCopy.FormId());
    if (!pActor || pActor->IsDead())
        return;
    const uint32_t cHandle = pActor->GetHandle().handle.iBits;
    MainLoopTasks::Queue([cHandle] { ResumeCopyGraph(cHandle, 0); });
}

void SkyrimBridge::DeleteActor(uint32_t aFormId) noexcept
{
    BridgeTrail::Record("DeleteActor", aFormId);
    // Engine Delete is for dynamically-created references only. Never delete
    // the local player or an NPC reference that belongs to the save/plugin.
    if ((aFormId & 0xFF000000u) != 0xFF000000u) return;
    GuestScripts::SetGuest(aFormId, false);
    if (const auto* actor = GetActor(aFormId))
        actor->Delete();
}

bool SkyrimBridge::IsBleedingOut(uint32_t aFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
        return pActor->actorState.IsBleedingOut();
    return false;
}

uint32_t SkyrimBridge::GetActorBaseFormId(uint32_t aFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
        return pActor->baseForm ? pActor->baseForm->formID : 0;
    return 0;
}

bool SkyrimBridge::SetActorBaseFormId(const CopyActor& acCopy, uint32_t aBaseFormId) noexcept
{
    BridgeTrail::Record("SetActorBaseFormId", acCopy.FormId(), aBaseFormId);
    Actor* pActor = GetActor(acCopy.FormId());
    TESNPC* pNpc = Cast<TESNPC>(TESForm::GetById(aBaseFormId));
    if (!pActor || !pNpc)
        return false;
    if (pActor->baseForm != pNpc)
    {
        WorldCalls::SetBaseObject(*pActor, pNpc);
    }
    return true;
}

std::string SkyrimBridge::GetActorDisplayName(uint32_t aFormId) const noexcept
{
    if (Actor* pActor = GetActor(aFormId))
        return pActor->GetDisplayFullName();
    return {};
}

void SkyrimBridge::SetActorDisplayName(uint32_t aFormId, const std::string& acName) noexcept
{
    if (Actor* pActor = GetActor(aFormId))
    {
        pActor->extraData.SetCustomName(acName.c_str(), true);
        spdlog::debug("Actor {:X} named '{}'", aFormId, acName);
    }
}

void SkyrimBridge::SetActorBaseLevel(const CopyActor& acCopy, uint16_t aLevel) noexcept
{
    if (Actor* pActor = GetActor(acCopy.FormId()))
        if (auto* pNpc = Cast<TESNPC>(pActor->baseForm))
        {
            pNpc->actorData.level = aLevel;
            pNpc->MarkChanged(0x2); // TESActorBaseData::SetLevel (14385): CHANGE_ACTOR_BASE_DATA
        }
}

float SkyrimBridge::GetActorBaseWeight(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    const TESNPC* pNpc = pActor ? Cast<TESNPC>(pActor->baseForm) : nullptr;
    return pNpc ? pNpc->weight : 50.f;
}

uint32_t SkyrimBridge::GetActorRaceFormId(uint32_t aFormId) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
        return pActor->race ? pActor->race->formID : 0;
    return 0;
}

bool SkyrimBridge::ActorHas3D(uint32_t aFormId) const noexcept
{
    if (Actor* pActor = GetActor(aFormId))
        return pActor->GetNiNode() != nullptr;
    return false;
}

bool SkyrimBridge::IsActorCopy(uint32_t aFormId) const noexcept
{
    Actor* pActor = GetActor(aFormId);
    return pActor && ExtensionOf(*pActor)->IsCopy();
}

std::vector<uint32_t> SkyrimBridge::GetLoadedActorFormIds() const noexcept
{
    std::vector<uint32_t> formIds;
    ProcessLists* const pProcessLists = ProcessLists::Get();
    if (!pProcessLists)
        return formIds;

    for (uint32_t i = 0; i < pProcessLists->highActorHandleArray.length; ++i)
    {
        TESObjectREFR* const pRefr = TESObjectREFR::GetByHandle(pProcessLists->highActorHandleArray[i]);
        if (pRefr && pRefr->GetNiNode())
            formIds.push_back(pRefr->formID);
    }
    return formIds;
}

bool SkyrimBridge::IsActorTemporary(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return false;
    return pActor->IsTemporary();
}

bool SkyrimBridge::IsActorMount(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return false;
    return pActor->IsMount();
}

bool SkyrimBridge::IsActorVampireLord(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return false;
    return pActor->IsVampireLord();
}

bool SkyrimBridge::IsActorStillLoading(uint32_t aFormId) const noexcept
{
    const auto* pActor = GetActor(aFormId);
    return pActor && pActor->IsStillLoading();
}

bool SkyrimBridge::IsActorDisabled(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return false;
    return pActor->IsDisabled();
}

bool SkyrimBridge::IsActorDeleted(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->IsDeleted();
}

void SkyrimBridge::EnableActor(uint32_t aFormId) noexcept
{
    BridgeTrail::Record("EnableActor", aFormId);
    Actor* pActor = GetActor(aFormId);
    if (pActor)
        pActor->EnableImpl();
}

void SkyrimBridge::SetActorHidden(uint32_t aFormId, bool aHidden) noexcept
{
    BridgeTrail::Record("SetActorHidden", aFormId, static_cast<uint32_t>(aHidden));
    Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return;
    // HookEnable and HookSetDisabled read it.
    HiddenCopies::Set(aFormId, aHidden);
    if (aHidden && !pActor->IsDisabled())
        pActor->DisableImpl();
}

void SkyrimBridge::DisableActor(const CopyActor& acCopy, bool aDelete) noexcept
{
    BridgeTrail::Record("DisableActor", acCopy.FormId(), static_cast<uint32_t>(aDelete));
    Actor* pActor = GetActor(acCopy.FormId());
    if (!pActor)
        return;
    // TESObjectREFR::Disable (19801, vfunc DisableImpl), as the world state's enabled row applies it.
    if (!pActor->IsDisabled())
        pActor->DisableImpl();
    if (aDelete)
        pActor->SetDelete(true);
}

void SkyrimBridge::SetActorIgnoreFriendlyHit(const CopyActor& acCopy, bool aIgnore) noexcept
{
    BridgeTrail::Record("SetActorIgnoreFriendlyHit", acCopy.FormId(), static_cast<uint32_t>(aIgnore));
    Actor* pActor = GetActor(acCopy.FormId());
    if (pActor)
        pActor->SetIgnoreFriendlyHit(aIgnore);
}

void SkyrimBridge::SetActorNotOnStealthMeter(const CopyActor& acCopy, bool aNotShown) noexcept
{
    BridgeTrail::Record("SetActorNotOnStealthMeter", acCopy.FormId(), static_cast<uint32_t>(aNotShown));
    if (Actor* pActor = GetActor(acCopy.FormId()))
        pActor->SetNotShowOnStealthMeter(aNotShown);
}

void SkyrimBridge::SetActorPlayerFaction(const CopyActor& acCopy) noexcept
{
    BridgeTrail::Record("SetActorPlayerFaction", acCopy.FormId());
    if (Actor* pActor = GetActor(acCopy.FormId()))
        pActor->JoinPlayerFaction();
}

void SkyrimBridge::SetActorCommandingActor(const CopyActor& acCopy, uint32_t aCommanderFormId) noexcept
{
    BridgeTrail::Record("SetActorCommandingActor", acCopy.FormId(), aCommanderFormId);
    Actor* pActor = GetActor(acCopy.FormId());
    const Actor* pCommander = GetActor(aCommanderFormId);
    if (pActor && pCommander)
        pActor->SetCommandingActor(pCommander->GetHandle());
}

uint32_t SkyrimBridge::GetActorCommandingActorFormId(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return 0;
    auto handle = pActor->GetCommandingActor();
    if (!handle)
        return 0;
    return handle->formID;
}

void SkyrimBridge::ActorFixVampireLordModel(const CopyActor& acCopy) noexcept
{
    BridgeTrail::Record("ActorFixVampireLordModel", acCopy.FormId());
    Actor* pActor = GetActor(acCopy.FormId());
    if (pActor)
        ItemCalls::FixVampireLordModel(*pActor);
}

void SkyrimBridge::ActorPutOnMount(const CopyActor& acRider, uint32_t aMountFormId) noexcept
{
    BridgeTrail::Record("ActorPutOnMount", acRider.FormId(), aMountFormId);
    Actor* pRider = GetActor(acRider.FormId());
    Actor* pMount = GetActor(aMountFormId);
    if (pRider && pMount)
        pRider->PutOnMount(pMount);
}

void SkyrimBridge::ActorEndRide(const CopyActor& acRider) noexcept
{
    BridgeTrail::Record("ActorEndRide", acRider.FormId());
    Actor* pRider = GetActor(acRider.FormId());
    if (pRider && pRider->actorState.GetSitSleepState() != ReplayState::kSitWantsToStand)
        pRider->EndRideNow();
}

void SkyrimBridge::ActorSeatOnMount(const CopyActor& acRider, uint32_t aMountFormId) noexcept
{
    BridgeTrail::Record("ActorSeatOnMount", acRider.FormId(), aMountFormId);
    Actor* pRider = GetActor(acRider.FormId());
    Actor* pMount = GetActor(aMountFormId);
    if (pRider && pMount)
        pRider->SeatOnMount(pMount);
}

uint32_t SkyrimBridge::GetActorMount(uint32_t aRiderFormId) const noexcept
{
    const Actor* pRider = GetActor(aRiderFormId);
    const TESObjectREFR* pMount = pRider ? pRider->GetRiddenMount() : nullptr;
    return pMount ? pMount->formID : 0;
}

void SkyrimBridge::ActorHoldMount(uint32_t aRiderFormId, uint32_t aMountFormId) noexcept
{
    Actor* pRider = GetActor(aRiderFormId);
    Actor* pMount = GetActor(aMountFormId);
    if (pRider && pMount)
        pMount->HoldRider(pRider, false);
}

uint8_t SkyrimBridge::GetActorSitState(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor ? pActor->actorState.GetSitSleepState() : 0;
}

void SkyrimBridge::ActorFinishDismount(const CopyActor& acRider) noexcept
{
    BridgeTrail::Record("ActorFinishDismount", acRider.FormId());
    if (Actor* pRider = GetActor(acRider.FormId()))
        pRider->FinishDismount();
}

void SkyrimBridge::ActorEndMountPair(uint32_t aMountFormId) noexcept
{
    if (Actor* pMount = GetActor(aMountFormId))
        pMount->EndMountPair();
}

uint32_t SkyrimBridge::SpawnActorFromNpc(uint32_t aNpcFormId) noexcept
{
    BridgeTrail::Record("SpawnActorFromNpc", aNpcFormId);
    TESNPC* pNpc = Cast<TESNPC>(TESForm::GetById(aNpcFormId));
    if (!pNpc)
        return 0;
    const Actor* pActor = CharacterCalls::Create(pNpc);
    return pActor ? pActor->formID : 0;
}

uint32_t SkyrimBridge::CreateCustomActor(const std::string& acAppearance, uint32_t aChangeFlags, float aWeight) noexcept
{
    BridgeTrail::Record("CreateCustomActor", aChangeFlags);
    TESNPC* pNpc = CharacterCalls::CreateNpc(acAppearance, aChangeFlags);
    if (!pNpc)
        return 0;
    pNpc->weight = aWeight; // before the actor's 3D, which takes its build from it
    const Actor* pActor = CharacterCalls::Create(pNpc);
    return pActor ? pActor->formID : 0;
}

bool SkyrimBridge::ApplyActorLooks(const CopyActor& acCopy, const std::string& acAppearance, uint32_t aChangeFlags, float aWeight) noexcept
{
    Actor* pActor = GetActor(acCopy.FormId());
    TESNPC* pNpc = pActor ? Cast<TESNPC>(pActor->baseForm) : nullptr;
    if (!pNpc || !pNpc->IsTemporary() || !FormState::Load(*pNpc, aChangeFlags, acAppearance))
        return false;
    pNpc->weight = aWeight;
    if (pActor->race != pNpc->raceForm.race)
        pActor->SwitchRace(pNpc->raceForm.race, false);
    else
        pActor->DoReset3D(true);
    return true;
}

uint32_t SkyrimBridge::SerializeActorNpc(uint32_t aFormId, std::string& aBuffer) noexcept
{
    BridgeTrail::Record("SerializeActorNpc", aFormId);
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return 0;
    const TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
        return 0;
    const uint32_t cFlags = NpcSnapshot::SaveFlags(pNpc->GetChangeFlags(), pActor == PlayerCharacter::Get(),
                                                 pNpc->IsTemporary(), pNpc->GetTemplateBase() != nullptr);
    FormState::Save(*pNpc, cFlags, aBuffer);
    return cFlags;
}

void SkyrimBridge::MarkActorNpcChanged(const OwnedActor& acOwned, uint32_t aFlags) noexcept
{
    BridgeTrail::Record("MarkActorNpcChanged", acOwned.FormId(), aFlags);
    const Actor* pActor = GetActor(acOwned.FormId());
    if (!pActor)
        return;
    TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (pNpc)
        pNpc->MarkChanged(aFlags);
}

uint32_t SkyrimBridge::GetActorNpcTemplateBaseFormId(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return 0;
    const TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    if (!pNpc)
        return 0;
    if (!pNpc->IsTemporary())
        return 0;
    const TESNPC* pTemplate = pNpc->GetTemplateBase();
    return pTemplate ? pTemplate->formID : 0;
}

bool SkyrimBridge::IsActorNpcTemporary(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return false;
    const TESNPC* pNpc = Cast<TESNPC>(pActor->baseForm);
    return pNpc ? pNpc->IsTemporary() : false;
}

bool SkyrimBridge::IsActorLeveled(uint32_t aFormId) const noexcept
{
    const auto* pExtra = GetLeveledCreature(GetActor(aFormId));
    return pExtra && pExtra->originalBase;
}

// As ExtraDataList::LoadGame's ExtraLeveledCreature case (0x140177F8F): 14375(original, pick), the pick recorded, the
// new base set. The old temporary is left: a queued 3D load can still read it (leveled-copy-base.md).
bool SkyrimBridge::RelevelActor(const CopyActor& acCopy, uint32_t aPickId) noexcept
{
    BridgeTrail::Record("RelevelActor", acCopy.FormId(), aPickId);
    Actor* pActor = GetActor(acCopy.FormId());
    auto* pExtra = GetLeveledCreature(pActor);
    auto* pOriginal = pExtra ? Cast<TESNPC>(pExtra->originalBase) : nullptr;
    auto* pPick = Cast<TESNPC>(TESForm::GetById(aPickId));
    if (!pOriginal || !pPick)
        return false;
    TESNPC* pBuilt = TESNPC::BuildLeveled(pOriginal, pPick);
    if (!pBuilt)
        return false;
    pExtra->templateBase = pPick;
    WorldCalls::SetBaseObject(*pActor, pBuilt);
    return true;
}

Tints SkyrimBridge::GetActorFaceTints(uint32_t aFormId) const noexcept
{
    // Player-specific: only player has face tints in Skyrim
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || pPlayer->formID != aFormId)
        return {};

    Tints result;
    const auto& tints = pPlayer->GetTints();
    result.Entries.resize(tints.length);
    for (auto i = 0u; i < tints.length; ++i)
    {
        result.Entries[i].Alpha = tints[i]->alpha;
        result.Entries[i].Color = tints[i]->color;
        result.Entries[i].Type = tints[i]->type;
        if (tints[i]->texture)
            result.Entries[i].Name = tints[i]->texture->name.AsAscii();
    }
    return result;
}

void SkyrimBridge::SetupActorFaceGen(uint32_t aFormId) noexcept
{
    BridgeTrail::Record("SetupActorFaceGen", aFormId);
    // FaceGen setup is entity-based; this is a no-op at bridge level
    // Actual setup happens in CharacterService::OnCharacterSpawn via FaceGenSystem::Setup
}

bool SkyrimBridge::IsActorFacePainted(uint32_t aFormId) const noexcept
{
    Actor* pActor = GetActor(aFormId);
    return pActor && FaceGenSystem::IsPainted(pActor);
}

bool SkyrimBridge::PaintActorFace(uint32_t aFormId, const Tints& acTints) noexcept
{
    BridgeTrail::Record("PaintActorFace", aFormId);
    Actor* pActor = GetActor(aFormId);
    return pActor && FaceGenSystem::Paint(pActor, acTints);
}
