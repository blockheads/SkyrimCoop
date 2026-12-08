#include <Actor.h>
#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <Combat/CombatTargetSelector.h>
#include <Combat/PartyAggro.h>
#include <CopyCombat.h>
#include <CopyCombatGroups.h>
#include <characters/ActorDamagedEvent.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/BGSEncounterZone.h>
#include <combat/ActorUpkeep.h>
#include <ActorExtension.h>
#include <Havok/Raycast.h>
#include <combat/PartyThreat.h>
#include <core/World.h>
#include <atomic>
#include <cmath>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <ActorStateCalls.h>
#include <CombatCalls.h>

namespace
{
// Who is angry with which guest's copy: actor << 32 | copy. Read lock-free from the AI threads' reaction hooks
// (IsPartyEnemy); only the main thread writes.
constexpr size_t cAngerSlots = 32;
std::atomic<uint64_t> s_angerKeys[cAngerSlots]{};
bool s_angerFought[cAngerSlots]{}; // main thread only: has fought them since getting angry
std::atomic<size_t> s_angerCount{0};

uint64_t AngerKey(const Actor* apActor, const Actor* apOther) noexcept
{
    return (uint64_t(apActor->formID) << 32) | apOther->formID;
}
} // namespace

void CombatCalls::MarkAngryWithRemotePlayer(const Actor* apActor, const Actor* apRemotePlayer) noexcept
{
    const uint64_t cKey = AngerKey(apActor, apRemotePlayer);
    size_t free = cAngerSlots;
    for (size_t i = 0; i < cAngerSlots; ++i)
    {
        const uint64_t cSlot = s_angerKeys[i].load(std::memory_order_relaxed);
        if (cSlot == cKey)
            return;
        if (cSlot == 0 && free == cAngerSlots)
            free = i;
    }
    if (free == cAngerSlots)
        return;
    s_angerFought[free] = false;
    s_angerKeys[free].store(cKey, std::memory_order_release);
    s_angerCount.fetch_add(1, std::memory_order_relaxed);
}

void UpdateRemotePlayerAnger() noexcept
{
    if (s_angerCount.load(std::memory_order_relaxed) == 0)
        return;

    for (size_t i = 0; i < cAngerSlots; ++i)
    {
        const uint64_t cKey = s_angerKeys[i].load(std::memory_order_relaxed);
        if (!cKey)
            continue;
        auto* pActor = Cast<Actor>(TESForm::GetById(static_cast<uint32_t>(cKey >> 32)));
        const auto* pRemotePlayer = Cast<Actor>(TESForm::GetById(static_cast<uint32_t>(cKey)));
        bool resolved = !pActor || !pRemotePlayer || pActor->IsDead() || !pActor->GetNiNode();
        // Skyrim decides when the fight is over (yield, flee, death, distance...): once the actor
        // has fought them and is out of combat, the anger is resolved, like the engine's own
        // "angry with player" for its player.
        if (!resolved)
        {
            Actor* pTarget = pActor->GetCombatTarget();
            s_angerFought[i] = PartyThreat::AngerFought(s_angerFought[i], pTarget && pTarget->GetExtension()->IsPlayer());
            if (s_angerFought[i] && !pActor->IsInCombat())
                resolved = true;
        }
        if (resolved)
        {
            spdlog::info("Anger of {:X} at remote player {:X} resolved", static_cast<uint32_t>(cKey >> 32), static_cast<uint32_t>(cKey));
            s_angerKeys[i].store(0, std::memory_order_release);
            s_angerCount.fetch_sub(1, std::memory_order_relaxed);
        }
    }
}

namespace PartyAggroNative
{
namespace
{
// Angry with one player's copy: every player's body is its enemy (PartyThreat::AngerCovers).
bool IsAngryWithParty(const Actor* apActor, Actor* apOther) noexcept
{
    if (!apActor || !apOther || s_angerCount.load(std::memory_order_relaxed) == 0)
        return false;
    const bool cOtherIsPlayer = apOther->GetExtension()->IsPlayer();
    for (const auto& cSlot : s_angerKeys)
        if (PartyThreat::AngerCovers(cSlot.load(std::memory_order_acquire), apActor->formID, cOtherIsPlayer))
            return true;
    return false;
}

std::atomic<std::shared_ptr<const PartyThreat::State>> s_state;
std::atomic<bool> s_active{false};

// Actor/Character/PlayerCharacter vfunc 0x104 all use 38606 on both supported runtimes.
struct HandleDamage : Hooks::OnOwned<38606>
{
    static void Hook(OwnedRef aVictim, Actor* apAttacker, float aDelta)
    {
        Real(aVictim.Get(), apAttacker, aDelta);
        if (s_active.load(std::memory_order_acquire) && apAttacker && !aVictim->GetExtension()->IsPlayer() &&
            std::isfinite(aDelta) && aDelta < 0)
            World::Post(ActorDamagedEvent{aVictim->formID, apAttacker->formID, -aDelta});
    }
};

// This game's actor, as a token: the attacker is the controller's, not an argument.
Actor* OwnedActor(Actor* apActor) noexcept
{
    const auto cSide = SideOf(apActor);
    const auto* pOwned = cSide ? std::get_if<OwnedRef>(&*cSide) : nullptr;
    return pOwned ? pOwned->Get() : nullptr;
}

// 47191 returns its 32-bit handle through the caller's second-argument buffer (vfunc 6).
struct SelectTarget : Hooks::Detour<47191>
{
    static uint32_t* Hook(CombatTargetSelectorStandard* apSelector, uint32_t* apResult)
    {
        auto* pResult = Real(apSelector, apResult);
        if (!pResult || !*pResult || !s_active.load(std::memory_order_acquire))
            return pResult;
        const auto cState = s_state.load(std::memory_order_acquire);
        if (!cState || !cState->Active)
            return pResult;
        const auto* pController = apSelector->pCombatController;
        auto* pActor = OwnedActor(pController ? pController->GetAttacker() : nullptr);
        if (!pActor || pActor->GetExtension()->IsPlayer() ||
            pActor->VirtIsDead(false) || ActorStateCalls::GetOwnCurrentScene(*pActor) || (pActor->actorState.flags1 >> 28) != 0 ||
            !cState->Combats.contains(pActor->formID))
            return pResult;
        const auto* pOriginal = TESObjectREFR::GetByHandle(*pResult);
        if (!pOriginal || !cState->IsPlayer(pOriginal->formID))
            return pResult;
        const auto* pCurrent = TESObjectREFR::GetByHandle(pController->targetHandle);
        if (!pCurrent || !cState->IsPlayer(pCurrent->formID))
            return pResult;
        auto* pGroup = pController->pCombatGroup;
        if (!pGroup)
            return pResult;
        std::vector<CombatTarget> targets;
        {
            const BSReadLockGuard guard(pGroup->lock);
            targets.assign(pGroup->targets.begin(), pGroup->targets.end());
        }
        ENGINE_FUNCTION(s_valid, 47196);
        auto* pZone = pActor->GetLocationEncounterZone();
        std::vector<PartyThreat::Candidate> candidates;
        std::vector<std::pair<uint32_t, uint32_t>> handles;
        for (const auto& cTarget : targets)
        {
            auto* pTarget = Cast<Actor>(TESObjectREFR::GetByHandle(cTarget.targetHandle));
            if (!pTarget || !cState->IsPlayer(pTarget->formID) || pTarget->VirtIsDead(false) || !pTarget->GetNiNode() ||
                !s_valid.Get()(apSelector, pActor, pTarget, pZone))
                continue;
            PartyThreat::Perception perception{
                .Known = (cTarget.flags & CombatTarget::KNOWN) != 0,
                .Lost = (cTarget.flags & CombatTarget::LOST) != 0,
                .Detection = cTarget.detectLevel,
                .Stealth = cTarget.stealthPoints,
                .Invisible = pTarget->GetActorValue(ActorValueInfo::kInvisibility) > 0,
                .Sneaking = pTarget->actorState.IsSneaking(),
            };
            if (!cState->CanTarget(pActor->formID, pTarget->formID, pCurrent->formID, perception) &&
                !perception.Invisible && !perception.Sneaking &&
                (pTarget->formID == pCurrent->formID || cState->RecentlyHit(pActor->formID, pTarget->formID)))
            {
                bool unused = false;
                perception.LineOfSight = pActor->HasLineOfSight(pTarget, unused);
                if (!perception.LineOfSight)
                    perception.ClearPath = GameRaycast::HasClearPath(pActor, pTarget);
            }
            if (!cState->CanTarget(pActor->formID, pTarget->formID, pCurrent->formID, perception))
                continue;
            const float cDistance =
                std::hypot(pTarget->position.x - pActor->position.x, pTarget->position.y - pActor->position.y,
                           pTarget->position.z - pActor->position.z);
            candidates.push_back({pTarget->formID, cDistance, true});
            handles.emplace_back(pTarget->formID, cTarget.targetHandle);
        }
        const uint32_t cChosen = cState->Resolve(pActor->formID, pCurrent->formID, pOriginal->formID, candidates);
        if (cChosen != pOriginal->formID)
            for (const auto& [cActor, cHandle] : handles)
                if (cActor == cChosen)
                {
                    *pResult = cHandle;
                    apSelector->hTarget.handle.iBits = cHandle;
                    if (cChosen != pCurrent->formID)
                        spdlog::debug("Party aggro: NPC {:08X} switches from {:08X} to {:08X}", pActor->formID,
                                      pCurrent->formID, cChosen);
                    break;
                }
        return pResult;
    }
};
Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<HandleDamage>();
    Hooks::Install<SelectTarget>();
});
} // namespace
bool IsPartyEnemy(Actor* apActor, Actor* apTarget) noexcept
{
    if (IsAngryWithParty(apActor, apTarget))
        return true;
    if (!apActor || !apTarget || !s_active.load(std::memory_order_acquire) || !apTarget->GetExtension()->IsPlayer() ||
        !OwnedActor(apActor) || apActor->GetExtension()->IsPlayer())
        return false;
    const auto cState = s_state.load(std::memory_order_acquire);
    return cState && cState->IsPartyFoe(apActor->formID, apTarget->formID);
}
void Publish(const PartyThreat::State& acState) noexcept
{
    if (!acState.Active)
    {
        s_active.store(false, std::memory_order_release);
        s_state.store({}, std::memory_order_release);
        return;
    }
    s_state.store(std::make_shared<const PartyThreat::State>(acState), std::memory_order_release);
    s_active.store(true, std::memory_order_release);
}
} // namespace PartyAggroNative

// The hooks that make a party enemy an enemy (IsPartyEnemy) to every check that asks.
namespace
{
struct IsHostileToActor : Hooks::Detour<37537>
{
    static bool Hook(Actor* apThis, Actor* apOther)
    {
        if (PartyAggroNative::IsPartyEnemy(apThis, apOther))
            return true;
        return Real(apThis, apOther);
    }
};

// The reaction (0 neutral, 1 enemy, 2 ally, 3 friend), cached (37666) or computed (37667): every player is the enemy
// of an actor angry with one or fighting one (combat-targets.md, A fight with one player is the party's).
constexpr int32_t cReactionEnemy = 1;

struct GetFactionReaction : Hooks::Detour<37666>
{
    static int32_t Hook(Actor* apThis, Actor* apOther)
    {
        if (PartyAggroNative::IsPartyEnemy(apThis, apOther))
            return cReactionEnemy;
        return Real(apThis, apOther);
    }
};

// The core "may this actor attack that one" check (CanAttackActor, IsHostileToActor and combat
// use it). It reads the relationship cached in the actor's knowledge of the other directly, which
// still says ally right after the actor got angry, so answer it here too.
struct ShouldAttack : Hooks::Detour<37534>
{
    static bool Hook(Actor* apThis, Actor* apOther, int32_t aAggression, uint8_t aFlags)
    {
        // Inside CopyCombatGroups::Hold the copy's owner's fight already answered it; a copy has no knowledge of its own.
        if (PartyAggroNative::IsPartyEnemy(apThis, apOther) || CopyCombatGroups::Holding())
            return true;
        const bool cPlayerCopy = apOther && apOther->GetExtension()->IsOtherPlayer();
        return Real(apThis, apOther, aAggression, CopyCombat::ShouldAttackMode(cPlayerCopy, aFlags));
    }
};

struct ComputeReaction : Hooks::Detour<37667>
{
    static int32_t Hook(Actor* apThis, Actor* apOther, bool aUnk)
    {
        if (PartyAggroNative::IsPartyEnemy(apThis, apOther))
            return cReactionEnemy;
        return Real(apThis, apOther, aUnk);
    }
};

Hooks::Initializer s_partyEnemyHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<IsHostileToActor>();
        Hooks::Install<GetFactionReaction>();
        Hooks::Install<ShouldAttack>();
        Hooks::Install<ComputeReaction>();
    });
} // namespace
