#include <CopyCombatGroups.h>

#include <Actor.h>
#include <ports/IActorBridge.h>
#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <Combat/CombatManager.h>
#include <CopyCombat.h>
#include <actorstate/AiStateChangeEvent.h>
#include <core/Counters.h>
#include <core/World.h>
#include <ActorExtension.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <ScopedSet.h>

// A copy holds a real controller and group filled from its owner's fight; nothing on this game decides for it
// (docs/re/systems/combat-targets.md, "A copy's combat").

CombatManager* CombatManager::Get() noexcept
{
    POINTER_SKYRIMSE(CombatManager*, s_manager, 405246);
    return *s_manager.Get();
}

CombatGroup* CombatManager::NewGroup() noexcept
{
    ENGINE_FUNCTION(s_newGroup, 46899);
    return s_newGroup.Get()(this);
}

float CombatManager::GetLowestStealthPoints(Actor* apActor) noexcept
{
    ENGINE_FUNCTION(s_lowestStealth, 46877);
    return s_lowestStealth.Get()(this, apActor);
}

namespace
{
thread_local bool s_holding = false;
// The owner's group key -> the copies holding it (main thread: SetCopyCombat). Their controllers lead to the group:
// the manager's array is not read (the combat job grows it without a lock, 46899).
std::unordered_map<uint64_t, std::vector<uint32_t>> s_holders;

// StartCombat's spinlock (403935) around the group primitives and storing the controller, taken as it does.
struct StartLock
{
    explicit StartLock(bool aHolding = true) noexcept
        : m_pLock(Acquire())
        , m_holding(s_holding, aHolding)
    {
    }
    ~StartLock() { _InterlockedExchange(m_pLock, 0); }
    NO_COPY_MOVE(StartLock);

private:
    static volatile long* Acquire() noexcept
    {
        POINTER_SKYRIMSE(volatile long, s_lock, 403935);
        volatile long* pLock = s_lock.Get();
        while (_InterlockedCompareExchange(pLock, 1, 0) != 0)
            Sleep(0);
        return pLock;
    }

    volatile long* m_pLock;
    ScopedSet<bool> m_holding; // this thread holds the lock (Holding())
};

Actor* ActorById(uint32_t aFormId) noexcept
{
    return aFormId ? Cast<Actor>(TESForm::GetById(aFormId)) : nullptr;
}

CombatGroup* GroupOf(const Actor& acActor) noexcept
{
    return acActor.pCombatController ? acActor.pCombatController->pCombatGroup : nullptr;
}

// A copy still holding the key leads to its group.
CombatGroup* OwnersGroup(uint64_t aKey) noexcept
{
    const auto cIt = aKey ? s_holders.find(aKey) : s_holders.end();
    if (cIt == s_holders.end())
        return nullptr;
    auto& holders = cIt->second;
    std::erase_if(holders, [aKey](uint32_t aFormId) {
        Actor* pActor = ActorById(aFormId);
        return !pActor || !pActor->GetExtension()->IsCopy() || pActor->GetExtension()->OwnerCombatGroup != aKey ||
               !GroupOf(*pActor);
    });
    return holders.empty() ? nullptr : GroupOf(*ActorById(holders.front()));
}

void Stop(Actor& aCopy) noexcept
{
    ENGINE_FUNCTION(s_stopCombat, 38566);
    s_stopCombat(&aCopy);
    aCopy.GetExtension()->OwnerCombatGroup = 0;
}

std::vector<uint32_t> TargetsOf(CombatGroup& aGroup) noexcept
{
    std::vector<uint32_t> targets;
    const BSReadLockGuard lock(aGroup.lock);
    for (const CombatTarget& cTarget : aGroup.targets)
        if (const TESObjectREFR* pTarget = TESObjectREFR::GetByHandle(cTarget.targetHandle))
            targets.push_back(pTarget->formID);
    return targets;
}

// Actor::StopCombat (38566, vfunc 0xE5). The engine drops a copy's held fight on a warp that resets its AI (37313's
// task 43): the copy's owner's state is put on it again.
struct StopCombat : Hooks::OnCopy<38566>
{
    static void Hook(CopyRef aCopy)
    {
        const bool cHeld = !s_holding && aCopy->pCombatController && aCopy->GetExtension()->OwnerCombatGroup;
        Real(aCopy.Get());
        if (!cHeld)
            return;
        aCopy->GetExtension()->OwnerCombatGroup = 0;
        World::Post(CopyCombatStoppedEvent{aCopy->formID});
    }
};

// CombatManager__StartCombatGroup (46873) / __JoinCombatGroup (46874): a group and controller for an actor. Not for a
// copy unless Hold puts its owner's fight on it (the allies-join path reaches 46874 without StartCombat).
struct StartCombatGroup : Hooks::OnCopy<46873>
{
    static CombatController* Hook(CombatManager* apManager, CopyRef aCopy, Actor* apTarget)
    {
        if (!CopyCombat::MayStart(true, s_holding))
        {
            COUNT("copy combat group refused", 1);
            return nullptr;
        }
        return Real(apManager, aCopy.Get(), apTarget);
    }

    // Skyrim's own start, past this hook: the owner's fight put on the copy (CopyCombatGroups::Hold, MatchTargets).
    static CombatController* Plain(CombatManager* apManager, Actor* apActor, Actor* apTarget) { return Real(apManager, apActor, apTarget); }
};

struct JoinCombatGroup : Hooks::OnCopy<46874>
{
    static CombatController* Hook(CombatManager* apManager, CopyRef aCopy, CombatGroup* apGroup)
    {
        if (!CopyCombat::MayStart(true, s_holding))
        {
            COUNT("copy combat group refused", 1);
            return nullptr;
        }
        return Real(apManager, aCopy.Get(), apGroup);
    }

    // Skyrim's own join, past this hook: the owner's group put on the copy (CopyCombatGroups::Hold).
    static CombatController* Plain(CombatManager* apManager, Actor* apActor, CombatGroup* apGroup) { return Real(apManager, apActor, apGroup); }
};

// Actor::UpdateCombat (38565, CommonLib void UpdateCombat()): the deciders are not run for a copy; its guard and its
// tail, UpdateCombatSearchState (37273: +0x104, kSearchingInCombat), are.
struct UpdateCombat : Hooks::OnCopy<38565>
{
    static void Hook(CopyRef aCopy)
    {
        if (CopyCombat::SkipsUpdate(aCopy->formFlags))
            return;
        ENGINE_FUNCTION(s_updateSearchState, 37273);
        s_updateSearchState(aCopy.Get());
    }
};

void MatchTargets(Actor& aCopy, CombatGroup& aGroup, const std::vector<uint32_t>& acOwnerTargets) noexcept
{
    const auto cChanges = CopyCombat::Diff(TargetsOf(aGroup), acOwnerTargets);
    if (!cChanges.Add.empty() || !cChanges.Remove.empty())
        spdlog::debug("Copy {:X} combat group {:X}: owner's targets {}, adds {}, removes {}", aCopy.formID,
                      aGroup.groupID, acOwnerTargets.size(), cChanges.Add.size(), cChanges.Remove.size());
    for (const uint32_t cTarget : cChanges.Add)
        if (Actor* pTarget = ActorById(cTarget))
            StartCombatGroup::Plain(CombatManager::Get(), &aCopy, pTarget); // with a controller: AddTarget (44704)
    if (cChanges.Remove.empty())
        return;
    ENGINE_FUNCTION(s_removeTarget, 44705);
    const BSWriteLockGuard lock(aGroup.lock);
    for (const uint32_t cTarget : cChanges.Remove)
        if (auto* pTarget = Cast<TESObjectREFR>(TESForm::GetById(cTarget)))
            s_removeTarget(&aGroup, pTarget);
}

Hooks::Initializer s_copyCombatGroupHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<StopCombat>();
    Hooks::Install<StartCombatGroup>();
    Hooks::Install<JoinCombatGroup>();
    Hooks::Install<UpdateCombat>();
});
} // namespace

namespace CopyCombatGroups
{
bool Holding() noexcept
{
    return s_holding;
}

bool HeldByOwners(const CombatGroup& acGroup) noexcept
{
    const BSReadLockGuard lock(const_cast<BSReadWriteLock&>(acGroup.lock)); // 44703 runs on the combat job, Hold on main
    if (acGroup.members.length == 0)
        return false;
    for (const CombatMember& cMember : acGroup.members)
    {
        // A member taken for a claim stays its owner's fight's (TakenForClaim): the rest are not pruned meanwhile.
        auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(cMember.hMember.handle.iBits));
        const auto* pExtension = pActor ? pActor->GetExtension() : nullptr;
        if (!pExtension || !(pExtension->IsCopy() || pExtension->TakenForClaim.load(std::memory_order_acquire)))
            return false;
    }
    return true;
}

std::vector<uint32_t> PlayerFoes(Actor& aPlayer) noexcept
{
    std::vector<uint32_t> foes;
    const CombatManager* pManager = CombatManager::Get();
    if (!pManager)
        return foes;
    ENGINE_FUNCTION(s_hasTarget, 44706); // takes the group's lock
    const StartLock cLock(false);
    for (uint16_t i = 0; i < pManager->groupsUsed; ++i)
    {
        CombatGroup* pGroup = pManager->groups[i];
        if (!pGroup || !s_hasTarget(pGroup, &aPlayer))
            continue;
        const BSReadLockGuard lock(pGroup->lock);
        std::vector<uint32_t> members;
        bool mirrorsFoes = false;
        for (const CombatMember& cMember : pGroup->members)
            if (auto* pMember = Cast<Actor>(TESObjectREFR::GetByHandle(cMember.hMember.handle.iBits)))
            {
                members.push_back(pMember->formID);
                mirrorsFoes |= CopyCombat::HoldsPlayerFoes(pMember->GetExtension()->OwnerCombatGroup);
            }
        if (!mirrorsFoes)
            foes.insert(foes.end(), members.begin(), members.end());
    }
    std::ranges::sort(foes);
    return foes;
}

void Hold(Actor& aCopy, const CopyCombatFields& acFields) noexcept
{
    CombatManager* pManager = CombatManager::Get();
    if (!pManager)
        return;
    auto* pExtension = aCopy.GetExtension();
    Actor* pFirstTarget = ActorById(acFields.TargetId);
    for (size_t i = 0; !pFirstTarget && i < acFields.GroupTargetIds.size(); ++i)
        pFirstTarget = ActorById(acFields.GroupTargetIds[i]);

    {
        const StartLock cLock;
        CombatGroup* pOwnerGroup = OwnersGroup(acFields.GroupKey);
        const bool cOwnerInCombat = acFields.State != 0;
        auto step = CopyCombat::Next(acFields.GroupKey, pExtension->OwnerCombatGroup, aCopy.pCombatController != nullptr,
                                     pOwnerGroup != nullptr, pFirstTarget != nullptr, cOwnerInCombat);
        if (step == CopyCombat::Step::kStop)
        {
            // Its owner left the group, or a controller from another key (a fight it had while this game's).
            Stop(aCopy);
            step = CopyCombat::Next(acFields.GroupKey, 0, false, pOwnerGroup != nullptr, pFirstTarget != nullptr,
                                    cOwnerInCombat);
        }
        // 46873 / 46874 return the controller; StartCombat stores it (0x1406C9755).
        CombatController* pNew = nullptr;
        if (step == CopyCombat::Step::kStart)
            pNew = StartCombatGroup::Plain(pManager, &aCopy, pFirstTarget);
        else if (step == CopyCombat::Step::kJoin)
            pNew = JoinCombatGroup::Plain(pManager, &aCopy, pOwnerGroup);
        else if (step == CopyCombat::Step::kStartEmpty)
            pNew = JoinCombatGroup::Plain(pManager, &aCopy, pManager->NewGroup()); // 46873 without its AddTarget
        if (pNew && !aCopy.pCombatController)
            aCopy.pCombatController = pNew;

        CombatGroup* pGroup = GroupOf(aCopy);
        if (!pGroup)
            return;
        pExtension->OwnerCombatGroup = acFields.GroupKey;
        auto& holders = s_holders[acFields.GroupKey];
        if (std::ranges::find(holders, aCopy.formID) == holders.end())
            holders.push_back(aCopy.formID);
        MatchTargets(aCopy, *pGroup, acFields.GroupTargetIds);
        const BSWriteLockGuard lock(pGroup->lock);
        pGroup->searchState = CopyCombat::SearchState(acFields.State);
    }
    CombatController* pController = aCopy.pCombatController;
    // A member out of combat stays in its group, as its owner does (41240 lists it): IsInCombat reads +0x43.
    pController->inactive = CopyCombat::Inactive(acFields.State);
    Actor* pTarget = ActorById(acFields.TargetId);
    if (pController->targetHandle != (pTarget ? pTarget->GetHandle().handle.iBits : 0))
        pController->SetTarget(pTarget); // 33235, writes Actor::currentCombatTarget too
}
} // namespace CopyCombatGroups
