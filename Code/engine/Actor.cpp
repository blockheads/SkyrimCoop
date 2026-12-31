#include <CopyCombatGroups.h>
#include <Actor.h>
#include <Interface/ItemMenuWatch.h>
#include <BSAnimationGraphManager.h>
#include <References.h>
#include <EquipManager.h>
#include <AI/AIProcess.h>
#include <Forms/SpellItem.h>
#include <Misc/MiddleProcess.h>
#include <Misc/TaskQueueInterface.h>
#include <Havok/bhkCharacterController.h>
#include <Havok/bhkCollision.h>
#include <Havok/Ragdoll.h>
#include <Misc/GameVM.h>
#include <DefaultObjectManager.h>
#include <Forms/TESNPC.h>
#include <Forms/TESFaction.h>
#include <Components/TESActorBaseData.h>
#include <ExtraData/ExtraFactionChanges.h>
#include <Memory.h>
#include <RefrInteraction.h>
#include <Combat/CombatController.h>


#include <TES.h>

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
#include <Functions/Papyrus.h>
#include <Functions/References.h>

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
} // namespace

uint16_t Actor::GetLevel() const noexcept
{
    ENGINE_FUNCTION(s_getLevel, 37334);
    return s_getLevel(this);
}

float Actor::HeadTrackRange() const noexcept
{
    POINTER_SKYRIMSE(float, normal, 370871);
    POINTER_SKYRIMSE(float, large, 370879);
    const auto* range = race && race->size == TESRace::kSizeExtraLarge ? large.Get() : normal.Get();
    return range ? *range : 0.f;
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

void Actor::SetCapsuleCollision(bool aCollides) noexcept
{
    const auto* pProcess = currentProcess;
    const auto* pController = pProcess && pProcess->middleProcess ? pProcess->middleProcess->charController : nullptr;
    const hkpRigidBody* pBody = pController ? pController->GetRigidBody() : nullptr;
    if (!pBody || !pBody->userData)
        return;
    uint32_t filter = 0;
    pController->GetCollisionFilterInfo(filter);
    if ((filter & 0x7F) != bhkCharacterController::kCapsuleLayer ||
        !(filter & bhkCharacterController::kFilterNoCollision) == aCollides)
        return;
    // bhkWorldObject::SetCollisionFilterInfo: its filter, re-filtered in the world.
    ENGINE_FUNCTION(s_setFilter, 37006);
    s_setFilter(pBody->userData, filter ^ bhkCharacterController::kFilterNoCollision);
}

void Actor::RefilterCapsule() noexcept
{
    const auto* pProcess = currentProcess;
    const auto* pController = pProcess && pProcess->middleProcess ? pProcess->middleProcess->charController : nullptr;
    // The player's is a shape phantom, an NPC's a rigid body: both are world objects behind this call.
    const hkpRigidBody* pBody = pController ? pController->GetRigidBody() : nullptr;
    if (!pBody || !pBody->userData)
        return;
    ENGINE_FUNCTION(s_updateCollisionFilter, 77794);
    s_updateCollisionFilter(pBody->userData);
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
    DoReset3D(true);

    pSetting->data = originalValue;
}

void Actor::SetLevelMod(uint32_t aLevel) noexcept
{
    ENGINE_FUNCTION(realSetLevelMod, 11806);

    const auto pExtraDataList = &extraData;

    realSetLevelMod(pExtraDataList, aLevel);
}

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

const GameList<ActiveEffect>& Actor::GetActiveEffects() noexcept
{
    ENGINE_FUNCTION(s_effects, 38795);
    return OrEmpty(s_effects(&magicTarget));
}

bool Actor::IsInCombat() const noexcept
{
    ENGINE_FUNCTION(isInCombat, 54945);
    auto* vm = GameVM::Get();
    return vm && vm->virtualMachine && isInCombat(vm->virtualMachine, 0, this);
}

Actor* Actor::GetCombatTarget() const noexcept
{
    ENGINE_FUNCTION(getCombatTarget, 54680);
    auto* vm = GameVM::Get();
    return vm && vm->virtualMachine ? getCombatTarget(vm->virtualMachine, 0, this) : nullptr;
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

void Actor::InterruptCast(bool abRefund) noexcept
{
    ENGINE_FUNCTION(s_interruptCast, 38757);

    s_interruptCast(this, abRefund);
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

void Actor::OnInteractionSeated() noexcept
{
    ENGINE_FUNCTION(s_onSeated, 41533);
    s_onSeated(this);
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

void Actor::FinishDismount() noexcept
{
    ENGINE_FUNCTION(s_finishDismount, 38696);
    s_finishDismount(this);
}

void Actor::EndRideNow() noexcept
{
    LeaveSeatNow();
    FinishDismount();
}

void Actor::LeaveSeatNow() noexcept
{
    ENGINE_FUNCTION(s_setSitSleepState, 39912);
    if (currentProcess)
    {
        uint32_t noFurniture = 0; // g_invalidRefHandle
        s_setSitSleepState(currentProcess, this, 0, &noFurniture, -1);
    }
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
    // The Papyrus native passes true, so essential bleedout is not death (dev-commands.md).
    ENGINE_FUNCTION(isDead, 37483);
    return isDead(const_cast<Actor*>(this), true);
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

void Actor::Reanimate() noexcept
{
    ENGINE_FUNCTION(s_setReanimated, 37490);
    s_setReanimated(this, true);
    actorState.flags2 &= ~ActorState::kGettingUpReanimated;
}

uint8_t Actor::GetCombatState() const noexcept
{
    ENGINE_FUNCTION(s_getCombatState, 38556);
    return static_cast<uint8_t>(s_getCombatState(const_cast<Actor*>(this)));
}
