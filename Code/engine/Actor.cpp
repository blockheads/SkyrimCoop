#include <CopyCombatGroups.h>
#include <Forms/BGSAction.h>
#include <Interface/ItemMenuWatch.h>
#include <Animation/ActorMediator.h>
#include <Animation/TESActionData.h>
#include <BSAnimationGraphManager.h>
#include <HookSwitch.h>
#include <BSCore/LockOrder.h>
#include <References.h>
#include <EquipManager.h>
#include <AI/AIProcess.h>
#include <Forms/SpellItem.h>
#include <Misc/MiddleProcess.h>
#include <Misc/TaskQueueInterface.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Havok/Ragdoll.h>
#include <Combat/WorldHits.h>
#include <Misc/GameVM.h>
#include <DefaultObjectManager.h>
#include <Forms/TESNPC.h>
#include <Forms/TESFaction.h>
#include <Components/TESActorBaseData.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <Memory.h>
#include <RefrInteraction.h>
#include <Forms/TESLevItem.h>
#include <Combat/CombatController.h>

#include <Papyrus/GuestScripts.h>
#include <Combat/HitOwnership.h>
#include <Combat/PartyAggro.h>
#include <magic/RemoveSpellEvent.h>

#include <TES.h>
#include <GuestNpcs.h>
#include <core/World.h>
#include <Bridges/PapyrusService.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESRace.h>

#include <Effects/ValueModifierEffect.h>

#include <Misc/InventoryEntry.h>
#include <ExtraData/ExtraCount.h>
#include <Misc/ActorKnowledge.h>
#include <Crime.h>

#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraInteraction.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraSoul.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <Forms/TESObjectCELL.h>


#include <BSAnimationGraphManager.h>
#include <Havok/hkbStateMachine.h>
#include <Havok/hkbBehaviorGraph.h>
#include <Forms/BGSOutfit.h>
#include <ScriptEquips.h>
#include <Forms/TESObjectARMO.h>


#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <RTTI.h>
#include <Utils.h>
#include <VersionDb.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Havok.h>
#include <Functions/Magic.h>
#include <Functions/Misc.h>
#include <Functions/References.h>
#include <MagicCalls.h>
#include <CharacterCalls.h>
#include <MovementCalls.h>
#include <WorldCalls.h>
#include <ItemCalls.h>
namespace
{
// Its first ragdoll body: the ragdoll's bodies are its 3D's (40063 and 39912 set them all at once), else null.
const hkpRigidBody* FirstBodyOf(const Actor& acActor) noexcept
{
    for (const bhkWorldObject* pBody : RagdollBodiesOf(acActor))
        if (pBody && pBody->referencedObject)
            return pBody->referencedObject;
    return nullptr;
}

uint8_t LayerOf(const hkpRigidBody* apBody) noexcept
{
    return apBody && apBody->world ? static_cast<uint8_t>(apBody->CollisionFilterInfo() & 0x7F) : 0;
}

// Actor::RemoveSpell (38717): this game's player's removal is sent.
struct RemoveActorSpell : Hooks::OnOwned<38717>
{
    static bool Hook(OwnedRef aOwned, MagicItem* apSpell)
    {
        const bool cResult = Real(aOwned.Get(), apSpell);
        if (cResult && aOwned->GetExtension()->IsPlayer())
        {
            RemoveSpellEvent removalEvent;
            removalEvent.TargetId = aOwned->formID;
            removalEvent.SpellId = apSpell->formID;
            World::Post(removalEvent);
        }
        return cResult;
    }

    // Skyrim's own removal, past this hook: not sent (Actor::RemoveSpell).
    static bool Plain(Actor* apActor, MagicItem* apSpell) { return Real(apActor, apSpell); }
};

struct CharacterConstructor : Hooks::Detour<40245>
{
    static Actor* Hook(Actor* apThis)
    {
        EMPTY_HOOK_PLACEHOLDER;

        Real(apThis);

        return apThis;
    }

    // Skyrim's own constructor, past this hook: an actor we make (Actor::New).
    static Actor* Plain(Actor* apThis)
    {
        return Real(apThis);
    }
};

struct CharacterConstructor2 : Hooks::Detour<40246>
{
    static Actor* Hook(Actor* apThis, uint8_t aUnk)
    {
        EMPTY_HOOK_PLACEHOLDER;

        Real(apThis, aUnk);

        return apThis;
    }
};

Hooks::Initializer s_actorHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<RemoveActorSpell>();
        Hooks::Install<CharacterConstructor>();
        Hooks::Install<CharacterConstructor2>();
    });
} // namespace

uint16_t Actor::GetLevel() const noexcept
{
    ENGINE_FUNCTION(s_getLevel, 37334);
    return s_getLevel(this);
}

bool Actor::CapsuleCollides() const noexcept
{
    const auto* pProcess = currentProcess;
    const auto* pController = pProcess && pProcess->middleProcess ? pProcess->middleProcess->charController : nullptr;
    if (!pController)
        return true;
    uint32_t filter = 0;
    pController->GetCollisionFilterInfo(filter);
    return (filter & 0x7F) != bhkCharacterController::kCapsuleLayer || !(filter & bhkCharacterController::kFilterNoCollision);
}

bool Actor::SetCapsuleCollision(bool aCollides) noexcept
{
    const auto* pProcess = currentProcess;
    const auto* pController = pProcess && pProcess->middleProcess ? pProcess->middleProcess->charController : nullptr;
    const hkpRigidBody* pBody = pController ? pController->GetRigidBody() : nullptr;
    if (!pBody || !pBody->userData)
        return false;
    uint32_t filter = 0;
    pController->GetCollisionFilterInfo(filter);
    if ((filter & 0x7F) != bhkCharacterController::kCapsuleLayer)
        return false;
    const uint32_t cWanted = aCollides ? filter & ~bhkCharacterController::kFilterNoCollision : filter | bhkCharacterController::kFilterNoCollision;
    if (cWanted != filter)
    {
        // bhkWorldObject::SetCollisionFilterInfo: its filter, re-filtered in the world.
        ENGINE_FUNCTION(s_setFilter, 37006);
        s_setFilter(pBody->userData, cWanted);
    }
    return true;
}

uint8_t Actor::BodiesLayer() const noexcept
{
    return LayerOf(FirstBodyOf(*this));
}

void Actor::QueueUpdate() noexcept
{
    auto* pSetting = INISettingCollection::Get()->GetSetting("bUseFaceGenPreprocessedHeads:General");
    const auto originalValue = pSetting->data;
    pSetting->data = 0;
    ENGINE_FUNCTION(QueueUpdate, 40255);

    QueueUpdate(this, true);

    pSetting->data = originalValue;
}

void Actor::SetLevelMod(uint32_t aLevel) noexcept
{
    ENGINE_FUNCTION(realSetLevelMod, 11806);

    const auto pExtraDataList = &extraData;

    realSetLevelMod(pExtraDataList, aLevel);
}

ActorExtension* Actor::GetExtension() noexcept
{
    ActorExtension* pExtension = nullptr;
    if (AsExActor())
        pExtension = static_cast<ActorExtension*>(AsExActor());
    else if (AsExPlayerCharacter())
        pExtension = static_cast<ActorExtension*>(AsExPlayerCharacter());

    if (pExtension)
        pExtension->EnsureCurrent();
    return pExtension;
}

ExActor* Actor::AsExActor() noexcept
{
    if (formType == Type && this != PlayerCharacter::Get())
        return static_cast<ExActor*>(this);

    return nullptr;
}

ExPlayerCharacter* Actor::AsExPlayerCharacter() noexcept
{
    if (this == PlayerCharacter::Get())
        return static_cast<ExPlayerCharacter*>(this);

    return nullptr;
}

extern thread_local bool g_forceAnimation;

// The weaponDraw or weaponSheathe event's result with no action: RightHandWeaponDrawHandler (42824, its handler
// unused), 37169. Both set the weapon state through ActorState vfunc 21, which skips a pending opposite request.
void Actor::ShowWeaponDrawn(bool aDrawn) noexcept
{
    ENGINE_FUNCTION(s_drawn, 42824);
    ENGINE_FUNCTION(s_sheathed, 37169);

    if (actorState.GetWeaponState() == 1)
        actorState.SetWeaponStateFlags(0);
    else if (actorState.GetWeaponState() == 4)
        actorState.SetWeaponStateFlags(3);
    if (aDrawn)
        s_drawn(nullptr, this);
    else
        s_sheathed(this);
}

void Actor::SetEssentialEx(bool aSet) noexcept
{
    SetEssential(aSet);
    if (TESNPC* pBase = Cast<TESNPC>(baseForm))
        pBase->actorData.SetEssential(aSet);
}

void Actor::JoinPlayerFaction() noexcept
{
    if (const auto* pPlayerFaction = Cast<TESFaction>(TESForm::GetById(0xDB1)))
        SetFactionRank(pPlayerFaction, 1);
}

void Actor::CastPermanentMagic(bool aWornItemEnchantments, bool aBaseSpells, bool aRaceSpells, bool aEveryActorAbility) noexcept
{
    ENGINE_FUNCTION(s_castPermanentMagic, 38753);
    s_castPermanentMagic(this, aWornItemEnchantments, aBaseSpells, aRaceSpells, aEveryActorAbility);
}

void Actor::DoReset3D(bool aUpdateWeight) noexcept
{
    ENGINE_FUNCTION(s_doReset3D, 40255);
    s_doReset3D(this, aUpdateWeight);
}

void Actor::ClearPowerCooldowns() noexcept
{
    ENGINE_FUNCTION(s_clear, 38825);
    s_clear(this);
}

void Actor::SetPowerCooldown(SpellItem* apPower, float aSeconds) noexcept
{
    ENGINE_FUNCTION(s_set, 38738);
    s_set(this, apPower, aSeconds);
}

GameList<ActiveEffect>* Actor::GetActiveEffects() noexcept
{
    ENGINE_FUNCTION(s_effects, 38795);
    return s_effects(&magicTarget);
}

bool Actor::IsInCombat() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsInCombat);
    return s_pIsInCombat(this);
}

Actor* Actor::GetCombatTarget() const noexcept
{
    PAPYRUS_FUNCTION(Actor*, Actor, GetCombatTarget);
    return s_pGetCombatTarget(this);
}

bool Actor::AddSpell(SpellItem* apSpell) noexcept
{
    ENGINE_FUNCTION(s_addSpell, 38716);
    return apSpell && s_addSpell(this, apSpell);
}

void Actor::SwitchRace(TESRace* apRace, bool aPlayer) noexcept
{
    ENGINE_FUNCTION(s_switchRace, 37925);
    if (apRace)
        s_switchRace(this, apRace, aPlayer);
}

bool MagicCalls::RemoveSpell(Actor& aActor, MagicItem* apSpell) noexcept
{
    if (!apSpell)
    {
        spdlog::error("{}: : apSpell is null", __FUNCTION__);
        return false;
    }
    return ::RemoveActorSpell::Plain(&aActor, apSpell);
}

bool Actor::HasPerk(uint32_t aPerkFormId) const noexcept
{
    return GetPerkRank(aPerkFormId) != 0;
}

uint8_t Actor::GetPerkRank(uint32_t aPerkFormId) const noexcept
{
    BGSPerk* pPerk = Cast<BGSPerk>(TESForm::GetById(aPerkFormId));
    if (!pPerk)
        return 0;
    ENGINE_FUNCTION(getPerkRank, 37698);

    return getPerkRank(this, pPerk);
}

GamePtr<Actor> CharacterCalls::New() noexcept
{
    auto* const pActor = Memory::Allocate<Actor>();

    ::CharacterConstructor::Plain(pActor);

    return {pActor};
}

void Actor::InterruptCast(bool abRefund) noexcept
{
    ENGINE_FUNCTION(s_interruptCast, 38757);

    s_interruptCast(this, abRefund);
}

bool Actor::IsWearingBodyPiece() const noexcept
{
    return GetContainerChanges()->GetArmor(32) != nullptr;
}

bool Actor::ShouldWearBodyPiece() const noexcept
{
    const TESNPC* pBase = Cast<TESNPC>(baseForm);
    if (!pBase)
        return false;

    const BGSOutfit* pDefaultOutfit = pBase->outfits[0];
    if (!pDefaultOutfit)
        return false;

    for (auto* pItem : pDefaultOutfit->outfitItems)
    {
        const TESObjectARMO* pArmor = nullptr;

        if (pItem->formType == FormType::Armor)
            pArmor = Cast<TESObjectARMO>(pItem);
        else if (pItem->formType == FormType::LeveledItem)
        {
            const TESLevItem* pLevItem = Cast<TESLevItem>(pItem);
            if (!pLevItem || !pLevItem->pLeveledListA || !pLevItem->pLeveledListA->pForm)
                continue;

            pArmor = Cast<TESObjectARMO>(pLevItem->pLeveledListA->pForm);
        }
        else
            continue;

        if (!pArmor)
            continue;

        if (pArmor->IsBodyPiece()) 
            return true;
    }

    return false;
}

// Get owner of a summon or raised corpse
Actor* Actor::GetCommandingActor() const noexcept
{
    if (currentProcess && currentProcess->middleProcess && currentProcess->middleProcess->commandingActor)
    {
        const auto handle = currentProcess->middleProcess->commandingActor.handle;
        auto* pOwner = Cast<Actor>(TESObjectREFR::GetByHandle(handle.iBits));
        return pOwner;
    }

    return nullptr;
}

// Get owner of a summon or raised corpse
void Actor::SetCommandingActor(BSPointerHandle<TESObjectREFR> aCommandingActor) noexcept
{
    if (currentProcess && currentProcess->middleProcess)
    {
        currentProcess->middleProcess->commandingActor = aCommandingActor;
        if (aCommandingActor)
            flags2 |= ActorFlags::IS_COMMANDED_ACTOR;
        else
            flags2 &= ~ActorFlags::IS_COMMANDED_ACTOR;
    }
}

bool Actor::IsPlayerSummon() const noexcept
{
    const Actor* pCommandingActor = GetCommandingActor();
    return pCommandingActor && pCommandingActor->formID == 0x14;
}

TESForm* Actor::GetCurrentLocation()
{
    // we use the safe function which also
    // checks the form type
    ENGINE_FUNCTION(s_getActorLocation, 19812);
    return s_getActorLocation(this);
}

float Actor::GetActorValue(uint32_t aId) const noexcept
{
    return EngineVirtual(actorValueOwner).GetValue(aId);
}

float Actor::GetActorPermanentValue(uint32_t aId) const noexcept
{
    return EngineVirtual(actorValueOwner).GetPermanentValue(aId);
}

float Actor::GetActorValueModifier(ActorValueOwner::ForceMode aMode, uint32_t aId) const noexcept
{
    // CommonLibSSE-NG Actor::GetActorValueModifier (38469).
    ENGINE_FUNCTION(s_modifier, 38469);
    return s_modifier(this, static_cast<uint32_t>(aMode), aId);
}

float Actor::GetActorTemporaryValue(uint32_t aId) const noexcept
{
    return GetActorValueModifier(ActorValueOwner::ForceMode::TEMPORARY, aId);
}

void Actor::SetActorValue(uint32_t aId, float aValue) noexcept
{
    EngineVirtual(actorValueOwner).SetValue(aId, aValue);
}

void Actor::ForceActorValue(ActorValueOwner::ForceMode aMode, uint32_t aId, float aValue) noexcept
{
    const float initialValue = aMode == ActorValueOwner::ForceMode::PERMANENT 
                         ? GetActorPermanentValue(aId)
                         : GetActorValue(aId);

    if (aValue == initialValue)
        return;

    EngineVirtual(actorValueOwner).ForceCurrent(aMode, aId, aValue - initialValue);
}

void Actor::DamageHealth(float aDamage, Actor* apAttacker) noexcept
{
    // Actor::SetActorValueModifiers (38468), as DoDamage (37335) calls it: calls HandleHealthDamage (38606).
    ENGINE_FUNCTION(s_setActorValueModifiers, 38468);
    constexpr int32_t cDamageModifier = 2;
    s_setActorValueModifiers.Get()(this, cDamageModifier, ActorValueInfo::kHealth, -aDamage, apAttacker);
}

int32_t Actor::GetGoldAmount() const noexcept
{
    ENGINE_FUNCTION(s_getGoldAmount, 37527);
    return s_getGoldAmount(this);
}

void Actor::SetFactionRank(const TESFaction* apFaction, int8_t aRank) noexcept
{
    ENGINE_FUNCTION(s_setFactionRankInternal, 37677);

    s_setFactionRankInternal(this, apFaction, aRank);
}

void Actor::RemoveFromAllFactions() noexcept
{
    PAPYRUS_FUNCTION(void, Actor, RemoveFromAllFactions);

    s_pRemoveFromAllFactions(this);
}

bool Actor::PutOnMount(Actor* apMount) noexcept
{
    ENGINE_FUNCTION(s_construct, 40345); // MountInteraction::MountInteraction
    ENGINE_FUNCTION(s_attach, 41532);       // into the rider's and the mount's ExtraInteraction
    if (!apMount)
        return false;
    RefrInteraction* pInteraction = s_construct(Memory::Allocate(0x38), this, apMount);
    InterlockedIncrement(&pInteraction->refCount);
    s_attach(&pInteraction);
    if (InterlockedDecrement(&pInteraction->refCount) == 0)
        delete pInteraction;
    return true;
}

void Actor::SeatOnMount(Actor* apMount) noexcept
{
    const RefrInteraction* pLink = GetOwnInteraction();
    const bool cLinked = pLink && TESObjectREFR::GetByHandle(pLink->actorHandle) == this && TESObjectREFR::GetByHandle(pLink->targetHandle) == apMount;
    if (!cLinked && !PutOnMount(apMount))
        return;
    actorState.SetSitSleepStateFlags(3);
    OnInteractionSeated();
}

void Actor::OnInteractionSeated() noexcept
{
    ENGINE_FUNCTION(s_onSeated, 41533);
    s_onSeated(this);
}

bool Actor::SitOnMountQuick(Actor* apMount) noexcept
{
    return PutOnMount(apMount) && PutActorOnMountQuick();
}

TESObjectREFR* Actor::GetSeatFurniture() const noexcept
{
    ENGINE_FUNCTION(s_getOccupiedFurniture, 38708);
    // The engine leaves the handle set after the actor stands (actor-ai-and-copies.md).
    if (!actorState.GetSitSleepState())
        return nullptr;
    uint32_t handle = 0;
    s_getOccupiedFurniture(this, &handle);
    TESObjectREFR* pFurniture = TESObjectREFR::GetByHandle(handle);
    return pFurniture && pFurniture->formType != FormType::Character ? pFurniture : nullptr;
}

RefrInteraction* Actor::GetOwnInteraction() const noexcept
{
    const auto* pExtra = static_cast<const ExtraInteraction*>(extraData.GetByType(ExtraDataType::Interaction));
    return pExtra ? pExtra->interaction : nullptr;
}

TESObjectREFR* Actor::GetRiddenMount() const noexcept
{
    const RefrInteraction* pLink = GetOwnInteraction();
    if (!pLink || TESObjectREFR::GetByHandle(pLink->actorHandle) != this)
        return nullptr;
    return TESObjectREFR::GetByHandle(pLink->targetHandle);
}

void Actor::HoldRider(Actor* apRider, bool aReplace) noexcept
{
    RefrInteraction* pLink = apRider ? apRider->GetOwnInteraction() : nullptr;
    if (aReplace || !pLink)
    {
        RefrInteraction* pNone = nullptr;
        extraData.SetInteraction(&pNone);
    }
    if (pLink)
        extraData.SetInteraction(&pLink);
}

void Actor::EvaluatePackageNow(bool aResetAI) noexcept
{
    ENGINE_FUNCTION(s_evaluate, 37401);
    s_evaluate(this, true, aResetAI);
}

void Actor::EndMountPair() noexcept
{
    BSFixedString end("PairEnd");
    SendAnimationEvent(&end);
}

bool Actor::StopRidingQuick() noexcept
{
    ENGINE_FUNCTION(s_stopRidingQuick, 38705);
    return s_stopRidingQuick(this, 2);
}

void Actor::EndRideNow() noexcept
{
    ENGINE_FUNCTION(s_setSitSleepState, 39912);
    ENGINE_FUNCTION(s_finishDismount, 38696);
    if (currentProcess)
    {
        uint32_t noFurniture = 0; // g_invalidRefHandle
        s_setSitSleepState(currentProcess, this, 0, &noFurniture, -1);
    }
    s_finishDismount(this);
}

void Actor::FinishDismount() noexcept
{
    ENGINE_FUNCTION(s_finishDismount, 38696);
    s_finishDismount(this);
}

void Actor::GenerateMagicCasters() noexcept
{
    using CS = MagicSystem::CastingSource;

    for (int i = 0; i < 4; i++)
    {
        if (casters[i] == nullptr)
            casters[i] = Cast<ActorMagicCaster>(GetMagicCaster(static_cast<CS>(i)));
    }
}

bool Actor::IsDead() const noexcept
{
    PAPYRUS_FUNCTION(bool, Actor, IsDead);

    return s_pIsDead(this);
}

bool Actor::LiesInRagdoll() const noexcept
{
    return (IsDead() || actorState.GetKnockState() != 0) && IsInRagdollState();
}

bool Actor::IsInRagdollState() const noexcept
{
    ENGINE_FUNCTION(s_isInRagdollState, 37491);
    return s_isInRagdollState.Get()(this);
}

bool Actor::IsInDeferredKill() const noexcept
{
    ENGINE_FUNCTION(s_isInDeferredKill, 38619);
    return s_isInDeferredKill.Get()(this);
}

TESFaction* Actor::GetCrimeFaction() const noexcept
{
    ENGINE_FUNCTION(s_getCrimeFaction, 37380);
    return s_getCrimeFaction.Get()(this);
}

int32_t Actor::GetFactionReaction(Actor* apOther) const noexcept
{
    ENGINE_FUNCTION(s_getFactionReaction, 37666);
    return s_getFactionReaction(const_cast<Actor*>(this), apOther); // the engine takes it non-const, and only reads
}

bool Actor::IsHostileToActor(Actor* apOther) noexcept
{
    ENGINE_FUNCTION(s_isHostileToActor, 37537);
    return s_isHostileToActor.Get()(this, apOther);
}

bool Actor::CanBeKilledBy(Actor* apKiller) noexcept
{
    ENGINE_FUNCTION(s_canBeKilledBy, 37229);
    return s_canBeKilledBy.Get()(this, apKiller);
}

bool Actor::EngagingInCombat() noexcept
{
    ENGINE_FUNCTION(s_engagingInCombat, 38563);
    return s_engagingInCombat.Get()(this);
}

bool Actor::HasLineOfSight(TESObjectREFR* apTarget, bool& aUnknown) noexcept
{
    ENGINE_FUNCTION(s_hasLineOfSight, 53829);
    return s_hasLineOfSight.Get()(this, apTarget, aUnknown);
}

void Actor::StartDeferredKill() noexcept
{
    // Character::StartDeferredKill (38616), with the papyrus wrapper's argument.
    ENGINE_FUNCTION(s_startDeferredKill, 38616);
    s_startDeferredKill.Get()(this, true);
}

void Actor::EndDeferredKill() noexcept
{
    // Actor::EndDeferredKill (38618); a kill it held back is queued (task queue), after any kill made now.
    ENGINE_FUNCTION(s_endDeferredKill, 38618);
    s_endDeferredKill.Get()(this, true);
}

bool Actor::IsInKillMove() const noexcept
{
    // Actor::IsInKillMove (38615): either half of a kill move.
    ENGINE_FUNCTION(s_isInKillMove, 38615);
    return s_isInKillMove.Get()(this);
}

void Actor::EndPairs() noexcept
{
    // BGSSynchronizedAnimationManager::EndPairsOf 32809; its instances send the halves PairEnd, then PairedStop.
    ENGINE_FUNCTION(s_endPairsOf, 32809);
    POINTER_SKYRIMSE(void*, s_manager, 401100);
    const uint32_t cHandle = GetHandle().handle.iBits;
    s_endPairsOf.Get()(*s_manager.Get(), &cHandle);
    StopPairClip();
}

bool Actor::InPair() const noexcept
{
    ENGINE_FUNCTION(s_isInInstance, 32808);
    POINTER_SKYRIMSE(void*, s_manager, 401100);
    const uint32_t cHandle = GetHandle().handle.iBits;
    return *s_manager.Get() && s_isInInstance.Get()(*s_manager.Get(), &cHandle);
}

bool Actor::InPairClip() noexcept
{
    // The graph's bIsSynced, on through a pair's clip.
    BSFixedString name("bIsSynced");
    bool value = false;
    EngineVirtual(animationGraphHolder).GetVariableBool(&name, &value);
    return value;
}

void Actor::StopPairClip() noexcept
{
    // An attacker's KillMoveState leaves only on pairedStop, sent by the instance only if PairEnd went unanswered.
    BSFixedString stop("pairedStop");
    SendAnimationEvent(&stop);
}

void Actor::EnterKillMove(Actor* apKiller) noexcept
{
    ENGINE_FUNCTION(s_enterKillMove, 38613);
    s_enterKillMove.Get()(this, apKiller);
}

void Actor::EndKillMove() noexcept
{
    // Character 38614: clears the kill move flag, and kills an actor with a recorded killer.
    ENGINE_FUNCTION(s_endKillMove, 38614);
    s_endKillMove.Get()(this);
}

bool Actor::IsHeldByKillMove() const noexcept
{
    // In a deferred kill, as KillActorHandler tests it: a kill move holds its victim so until KillActor.
    return IsInKillMove() && IsInDeferredKill();
}

bool Actor::KillCounted() const noexcept
{
    const auto* pMiddle = currentProcess ? currentProcess->middleProcess : nullptr;
    return pMiddle && pMiddle->deferredKill > 1;
}

bool Actor::KillQueued() const noexcept
{
    const auto* pMiddle = currentProcess ? currentProcess->middleProcess : nullptr;
    return pMiddle && pMiddle->killQueued;
}

bool Actor::PerformPlainly(BGSAction* apAction) noexcept
{
    if (!apAction)
        return false;
    // Through 38949's own entry, as 42350's Func5 (41557) goes: our hook records and sends it, and its swing ends the
    // yield's blow guard (ReplayState::StartsAttack).
    ENGINE_FUNCTION(s_performAction, 38949);
    TESActionData actionData(2, this, apAction, nullptr);
    const bool cTaken = s_performAction.Get()(ActorMediator::Get(), &actionData) != 0;
    spdlog::debug("{:X} performs {:X} with no target: '{}' {}", formID, apAction->formID, actionData.eventName.AsAscii(), cTaken ? "taken" : "refused");
    return cTaken;
}

void Actor::Reset() noexcept
{
    using ObjectReference = TESObjectREFR;

    PAPYRUS_FUNCTION(void, ObjectReference, Reset, int, TESObjectREFR*);

    s_pReset(this, 0, nullptr);
}

void Actor::Respawn() noexcept
{
    Resurrect(false);
    Reset();
}

void Actor::Reanimate() noexcept
{
    ENGINE_FUNCTION(s_setReanimated, 37490);
    s_setReanimated(this, true);
    actorState.flags2 &= ~ActorState::kGettingUpReanimated;
}

bool Actor::IsVampireLord() const noexcept
{
    return race && race->formID == 0x200283A;
}



uint8_t Actor::GetCombatState() const noexcept
{
    ENGINE_FUNCTION(s_getCombatState, 38556);
    return static_cast<uint8_t>(s_getCombatState(const_cast<Actor*>(this)));
}
