// SkyrimBridge: hits, combat and death (IActorCombat).
#include "SkyrimBridgeInternal.h"

#include <AiStateEvents.h>
#include <CopyCombat.h>
#include <Functions/Actor.h>
#include <CombatCalls.h>
#include <ActorExtension.h>

bool SkyrimBridge::DamageActorHealth(const OwnedActor& acOwn, uint32_t aAttackerFormId, float aDamage) noexcept
{
    const uint32_t cFormId = acOwn.FormId();
    Breadcrumbs::Record("DamageActorHealth", cFormId, aAttackerFormId);
    Actor* pActor = GetActor(cFormId);
    // The kill move decides its victim's death: a hit now would only queue a kill credited to the local player
    // (EndDeferredKill 38618), not to the kill move's partner.
    if (!pActor || pActor->IsHeldByKillMove())
        return false;
    pActor->DamageHealth(aDamage, aAttackerFormId ? GetActor(aAttackerFormId) : nullptr);
    return true;
}

uint32_t SkyrimBridge::GetCombatTargetFormId(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor || !pActor->pCombatController)
        return 0;
    const Actor* pTarget = pActor->GetCombatTarget();
    return pTarget ? pTarget->formID : 0;
}

uint32_t SkyrimBridge::GetKillerFormId(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor || !pActor->IsDead())
        return 0;
    // Killer handle at Actor+0x108 (papyrus Actor.GetKiller, ID 54689 on 1.6.1170).
    const uint32_t cHandle = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(pActor) + 0x108);
    const TESObjectREFR* pKiller = TESObjectREFR::GetByHandle(cHandle);
    return pKiller ? pKiller->formID : 0;
}

void SkyrimBridge::ReactToAttack(const OwnedActor& acVictim, uint32_t aAttackerFormId) noexcept
{
    const uint32_t cVictimFormId = acVictim.FormId();
    Breadcrumbs::Record("ReactToAttack", cVictimFormId, aAttackerFormId);
    Actor* pVictim = GetActor(cVictimFormId);
    Actor* pAttacker = GetActor(aAttackerFormId);
    if (!pVictim || !pAttacker || pVictim == pAttacker)
        return;

    // A remote player's character carries their factions (PlayerFaction...), so allies and friends
    // of the player see it as one of their own and the engine's reaction below ignores its hits.
    // The engine only tolerates-then-retaliates for its own player, with these settings; apply the
    // same rule to remote players: after too many hits the victim fights them.
    if (ExtensionOf(*pAttacker)->IsOtherPlayer())
    {
        const int32_t cReaction = pVictim->GetFactionReaction(pAttacker);
        constexpr int32_t cAlly = 2, cFriend = 3;
        if (cReaction == cAlly || cReaction == cFriend)
        {
            const VersionDbPtr<int32_t> friendHitNonCombat(370673), friendHitCombat(370670);
            const VersionDbPtr<int32_t> allyHitNonCombat(370679), allyHitCombat(370676);
            const bool cInCombat = pVictim->IsInCombat();
            // NOLINTNEXTLINE(clang-analyzer-core.NullDereference): game settings always resolve
            const int32_t cAllowed = cReaction == cFriend ? *(cInCombat ? friendHitCombat : friendHitNonCombat).Get()
                                                          : *(cInCombat ? allyHitCombat : allyHitNonCombat).Get();

            // Hits per (victim, attacker); forgotten after a while, like the engine's friendly hits.
            struct Hits
            {
                int32_t Count{};
                std::chrono::steady_clock::time_point Last;
            };
            static std::unordered_map<uint64_t, Hits> s_friendlyHits;
            auto& hits = s_friendlyHits[(uint64_t(cVictimFormId) << 32) | aAttackerFormId];
            const auto cNow = std::chrono::steady_clock::now();
            // One spell arrives as one request per effect: those are the same hit.
            if (cNow - hits.Last < std::chrono::milliseconds(250))
                return;
            if (cNow - hits.Last > std::chrono::seconds(30))
                hits.Count = 0;
            hits.Last = cNow;

            spdlog::debug("ReactToAttack: {:X} hit by remote player {:X} ({}), friendly hit {}/{}", cVictimFormId,
                          aAttackerFormId, cReaction == cFriend ? "friend" : "ally", hits.Count + 1, cAllowed);
            if (++hits.Count <= cAllowed)
                return;

            hits.Count = 0;
            CombatCalls::MarkAngryWithRemotePlayer(pVictim, pAttacker);
            spdlog::info("ReactToAttack: {:X} is now angry with remote player {:X}", cVictimFormId, aAttackerFormId);
            // Now hostile: react to this hit the way the engine reacts to an enemy's (below).
        }
    }

    // Called by the engine's hit processing as Attacked(victim, attacker, 0, victim aggression)
    // (IDA: TESObjectREFR::sub_38586 at +0x1352 on 1.6.1170).
    ENGINE_FUNCTION(s_getAggression, 37671);
    ENGINE_FUNCTION(s_attacked, 38626);

    const uint32_t cAggression = s_getAggression.Get()(pVictim);
    s_attacked.Get()(pVictim, pAttacker, 0, cAggression);
    spdlog::debug("ReactToAttack: {:X} attacked by {:X} (aggression {})", cVictimFormId, aAttackerFormId, cAggression);
}

void SkyrimBridge::CopyLeaveKillMove(const CopyActor& acCopy) noexcept
{
    Actor* pActor = GetActor(acCopy.FormId());
    if (!pActor)
        return;
    Breadcrumbs::Record("CopyLeaveKillMove", acCopy.FormId());
    pActor->killerHandle = *TESObjectREFR::GetNullHandle();
    pActor->EndKillMove();
}

void SkyrimBridge::ActorHoldKill(const OwnedActor& acOwn, bool aHold) noexcept
{
    Breadcrumbs::Record("ActorHoldKill", acOwn.FormId(), static_cast<uint32_t>(aHold));
    if (Actor* pActor = GetActor(acOwn.FormId()))
        CombatCalls::HoldKill(*pActor, aHold);
}

bool SkyrimBridge::ActorKillCounted(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->KillCounted();
}

bool SkyrimBridge::ActorKillQueued(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->KillQueued();
}

void SkyrimBridge::KillActorBy(const OwnedActor& acOwn, uint32_t aKillerFormId) noexcept
{
    Breadcrumbs::Record("KillActorBy", acOwn.FormId(), aKillerFormId);
    if (Actor* pActor = GetActor(acOwn.FormId()))
        CombatCalls::KillBy(*pActor, aKillerFormId ? GetActor(aKillerFormId) : nullptr);
}

void SkyrimBridge::ActorYieldPair(const OwnedActor& acOwn, uint32_t aCopyFormId) noexcept
{
    Breadcrumbs::Record("ActorYieldPair", acOwn.FormId(), aCopyFormId);
    Actor* pOwn = GetActor(acOwn.FormId());
    Actor* pCopy = GetActor(aCopyFormId);
    if (pOwn && pCopy)
        AnimationBody::YieldPair(World::Get(), pCopy, pOwn);
}

bool SkyrimBridge::ActorPerformPlainly(const OwnedActor& acActor, uint32_t aActionId) noexcept
{
    Breadcrumbs::Record("ActorPerformPlainly", acActor.FormId(), aActionId);
    Actor* pActor = GetActor(acActor.FormId());
    return pActor && pActor->PerformPlainly(Cast<BGSAction>(TESForm::GetById(aActionId)));
}

bool SkyrimBridge::ActorCanPair(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && !pActor->IsDead() && (pActor->flags1 & Actor::kProcessMe) != 0 && !pActor->IsPlayerSummon();
}

void SkyrimBridge::CopyEnterKillMove(const CopyActor& acCopy, uint32_t aKillerFormId) noexcept
{
    Actor* pActor = GetActor(acCopy.FormId());
    if (!pActor)
        return;
    Breadcrumbs::Record("CopyEnterKillMove", acCopy.FormId(), aKillerFormId);
    pActor->EnterKillMove(aKillerFormId ? GetActor(aKillerFormId) : nullptr);
}

void SkyrimBridge::TakeTrapHit(const OwnedActor& acOwn, uint32_t aTrapFormId, const Payloads::TrapHit& acHit) noexcept
{
    Breadcrumbs::Record("TakeTrapHit", acOwn.FormId(), aTrapFormId);
    if (Actor* pActor = GetActor(acOwn.FormId()))
        Traps::TakeHit(*pActor, Cast<TESObjectREFR>(TESForm::GetById(aTrapFormId)), acHit);
}

void SkyrimBridge::StaggerActor(const OwnedActor& acOwn, float aMagnitude, uint32_t aHitterId) noexcept
{
    Actor* pActor = GetActor(acOwn.FormId());
    if (!pActor)
        return;
    // Actor::Stagger (37710): native perks, direction and the stagger action, without applying damage again.
    ENGINE_FUNCTION(s_stagger, 37710);
    s_stagger(pActor, aMagnitude, GetActor(aHitterId));
}

void SkyrimBridge::SetCopyCombat(const CopyActor& acCopy, const CopyCombatFields& acFields) noexcept
{
    // Out of its cell: collected (GarbageCollector::Add 36459 stopped its fight), no group for it.
    if (Actor* pActor = GetActor(acCopy.FormId()); pActor && pActor->parentCell)
        CopyCombatGroups::Hold(*pActor, acFields);
}

CombatGroupRead SkyrimBridge::GetCombatGroup(uint32_t aFormId) const noexcept
{
    CombatGroupRead read;
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return read;
    // The player fights with no controller: its own group holds its enemies (41261), else the groups targeting it.
    const bool cPlayer = pActor == PlayerCharacter::Get();
    CombatGroup* pGroup = cPlayer ? PlayerCharacter::Get()->combatGroup
                          : pActor->pCombatController ? pActor->pCombatController->pCombatGroup
                                                      : nullptr;
    if (!pGroup)
        return cPlayer ? CopyCombat::PlayerGroup(read, AiStateEvents::PlayerFoes()) : read;
    const BSReadLockGuard lock(pGroup->lock);
    read.Exists = true;
    read.Id = pGroup->groupID;
    for (const CombatTarget& cTarget : pGroup->targets)
        if (const TESObjectREFR* pTarget = TESObjectREFR::GetByHandle(cTarget.targetHandle))
            read.Targets.push_back(pTarget->formID);
    return read;
}
