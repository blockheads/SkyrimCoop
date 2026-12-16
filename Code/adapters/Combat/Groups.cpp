#include <Actor.h>
#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <Combat/CombatManager.h>
#include <Functions/AI.h>
#include <PlayerCharacter.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Combat/Fighting.h>
#include <algorithm>
#include <intrin.h>

namespace Coop::Native
{
namespace
{
thread_local bool s_holding{};

// Use StartCombat's lock across start/join and the store of the returned
// controller. Never walk the manager's resizable group array on this thread.
struct StartLock
{
    StartLock()
    {
        POINTER_SKYRIMSE(volatile long, spin, 403935);
        if (_InterlockedCompareExchange(spin.Get(), 1, 0) == 0)
            lock = spin.Get();
    }
    ~StartLock()
    {
        if (lock)
            _InterlockedExchange(lock, 0);
    }
    NO_COPY_MOVE(StartLock);
    volatile long* lock{};
};

// 44711 and 44704 acquire the group lock recursively. Claim an existing
// group without waiting before entering either routine with 403935 held.
struct GroupWrite
{
    GroupWrite() = default;
    bool Acquire(CombatGroup* apGroup)
    {
        if (!apGroup || !apGroup->lock.TryLockForWrite())
            return false;
        lock = &apGroup->lock;
        return true;
    }
    ~GroupWrite()
    {
        if (lock)
            lock->UnlockForWrite();
    }
    NO_COPY_MOVE(GroupWrite);
    BSReadWriteLock* lock{};
};

CombatGroup* Group(const Actor& aActor)
{
    return aActor.pCombatController ? aActor.pCombatController->pCombatGroup : nullptr;
}

std::optional<std::vector<uint32_t>> Targets(CombatGroup& aGroup)
{
    std::vector<uint32_t> result;
    GroupWrite read;
    if (!read.Acquire(&aGroup))
        return {};
    for (const auto& target : aGroup.targets)
        result.push_back(target.targetHandle);
    return result;
}

void StopCopy(Actor* apActor)
{
    const ScopedSet holding(s_holding, true);
    ENGINE_FUNCTION(stop, 38566);
    stop(apActor);
}
} // namespace

void Fighting::Stop(Actor* apActor, Engine::SignatureOf<38566>* apReal) const
{
    if (!Active() || s_holding || !apActor->pCombatController)
        return apReal(apActor);
    const auto view = Read();
    const auto* row = view ? view->Find(apActor) : nullptr;
    apReal(apActor);
    if (row && CombatCallbacks::RestoreStopped(row->side))
        view->input->Stopped(row->life);
}

bool Fighting::Copy(Actor* apActor) const
{
    return Active() && CombatCallbacks::BlockCombat(m_copies.Mode(apActor), s_holding);
}

bool Fighting::Held(CombatGroup* apGroup) const
{
    const auto view = Read();
    if (!view || view->copies.empty() || !apGroup)
        return false;
    const BSReadLockGuard guard(apGroup->lock);
    size_t copies = 0;
    for (const auto& member : apGroup->members)
        copies += view->copies.contains(member.hMember.handle.iBits);
    return CombatCallbacks::HoldGroup(apGroup->members.length, copies);
}

bool Fighting::Update(Actor* apActor) const
{
    if (!Active())
        return false;
    switch (CombatCallbacks::Update(m_copies.Mode(apActor), !(apActor->formFlags & 0x200000)))
    {
    case CombatStep::Native:
        return false;
    case CombatStep::Search:
    {
        ENGINE_FUNCTION(search, 37273);
        search(apActor);
        break;
    }
    case CombatStep::Skip:
        break;
    }
    return true;
}

bool Fighting::Attack(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags,
                      Engine::SignatureOf<37534>* apReal) const
{
    const bool holding = s_holding;
    const auto view = Read();
    const auto* other = view ? view->Find(apOther) : nullptr;
    const auto query = CombatCallbacks::Attack(other ? other->side : CombatSide::World, aFlags, holding,
                                               !holding && Hostile(apActor, apOther));
    return query.allowed || apReal(apActor, apOther, aAggression, query.flags);
}

std::optional<Fight> Fighting::Observe(ActorLife aActor) const
{
    const auto view = Read();
    if (!view || !m_canAct())
        return {};
    const auto ref = view->Resolve(aActor);
    const auto* actor = ref.Get();
    if (!actor)
        return {};
    const auto* player = PlayerCharacter::Get();
    const bool local = actor == player;
    Fight fight{aActor};
    fight.state = actor->GetCombatState();
    if (local && !fight.state && player->IsFlaggedInCombat())
        fight.state = 1;
    auto* group = local ? player->combatGroup : Group(*actor);
    if (!group)
        return fight;
    fight.group = group->groupID;
    const auto target = !local && actor->pCombatController ? actor->pCombatController->targetHandle : 0;
    const auto targets = Targets(*group);
    if (!targets)
        return {};
    for (const auto handle : *targets)
    {
        const Reference enemy(handle);
        if (const auto* row = view->Find(enemy.Get()); row && row->life != aActor)
        {
            fight.enemies.push_back(row->life);
            if (handle == target)
                fight.target = row->life;
            if (fight.enemies.size() == 128)
                break;
        }
    }
    return fight;
}

bool Fighting::Present(PlayerId aOwner, const Fight& aFight)
{
    const auto view = Read();
    if (!view || !m_canAct())
        return false;
    const auto copy = view->Resolve(aFight.body);
    auto* actor = copy.Get();
    if (!actor || !actor->parentCell || m_copies.Mode(actor) != ActorMode::Copy)
        return false;
    const auto id = aFight.body.actor;
    const auto it = m_held.find(id);
    if (!aFight.group && !actor->pCombatController)
    {
        m_held.erase(id);
        return true;
    }
    POINTER_SKYRIMSE(CombatManager*, manager, 405246);
    auto* service = *manager.Get();
    if (!service)
        return false;
    const auto key = aFight.group ? (static_cast<uint64_t>(aOwner) << 32) | *aFight.group : 0;
    const auto held = it == m_held.end() ? 0 : it->second.group;
    const auto target = view->Resolve(aFight.target);
    std::vector<ActorLife> present;
    if (target.Get())
        present.push_back(aFight.target);
    for (const auto body : aFight.enemies)
    {
        const auto enemy = view->Resolve(body);
        if (enemy.Get())
            present.push_back(body);
    }
    const auto first = view->Resolve(CombatCallbacks::OpeningTarget(aFight, present));
    std::vector<GroupHolder> holders;
    for (const auto& [other, holder] : m_held)
    {
        const auto ref = view->Resolve(holder.life);
        holders.push_back({holder.life, holder.group, ref.Get() && Group(*ref.Get())});
    }
    const auto member = view->Resolve(CombatCallbacks::GroupToJoin(id, key, holders));
    ENGINE_FUNCTION(start, 46873);
    ENGINE_FUNCTION(join, 46874);
    ENGINE_FUNCTION(empty, 46899);
    ENGINE_FUNCTION(remove, 44705);
    const auto step = [&](uint64_t aPrevious) {
        return CombatCallbacks::Group(key, aPrevious, actor->pCombatController != nullptr,
                                      member.Get() && Group(*member.Get()), first.Get() != nullptr, aFight.state != 0);
    };
    if (step(held) == GroupStep::Stop)
    {
        StopCopy(actor);
        m_held.erase(id);
        if (!key || Read() != view)
            return true;
    }
    {
        const StartLock startLock;
        if (!startLock.lock)
            return false;
        const ScopedSet holding(s_holding, true);
        const auto action = step(held);
        if (action == GroupStep::Stop)
            return false;
        auto* shared = member.Get() ? Group(*member.Get()) : nullptr;
        auto* existing = action == GroupStep::Join ? shared : Group(*actor);
        GroupWrite write;
        if (existing && !write.Acquire(existing))
            return false;
        CombatController* controller{};
        if (action == GroupStep::Start)
            controller = start(service, actor, first.Get());
        else if (action == GroupStep::Join)
            controller = join(service, actor, shared);
        else if (action == GroupStep::Empty)
        {
            if (auto* group = empty(service))
                controller = join(service, actor, group);
        }
        if (controller && !actor->pCombatController)
            actor->pCombatController = controller;
        auto* group = Group(*actor);
        if (CombatCallbacks::AfterGroup(group != nullptr) == GroupWork::Done)
            return true;
        m_held[id] = {aFight.body, actor->GetHandle().handle.iBits, key};
        if (existing ? existing != group : !write.Acquire(group))
            return false;
        std::vector<uint32_t> previous;
        for (const auto& entry : group->targets)
            previous.push_back(entry.targetHandle);
        for (const auto body : aFight.enemies)
        {
            const auto enemy = view->Resolve(body);
            if (enemy.Get() && !std::erase(previous, enemy.Get()->GetHandle().handle.iBits))
                start(service, actor, enemy.Get());
        }
        for (const auto handle : previous)
        {
            const Reference enemy(handle);
            if (enemy.Get())
                remove(group, enemy.Get());
        }
        group->searchState = aFight.state == 2 ? 1 : 0;
    }
    if (auto* controller = actor->pCombatController)
    {
        controller->inactive = !aFight.state;
        if (controller->targetHandle != (target.Get() ? target.Get()->GetHandle().handle.iBits : 0))
            controller->SetTarget(target.Get());
    }
    return true;
}

void Fighting::Release(const View& aView)
{
    for (const auto& [id, holder] : m_held)
    {
        const auto ref = aView.Resolve(holder.life);
        if (auto* actor = ref.Get(); actor && actor->pCombatController && m_copies.Mode(actor) == ActorMode::Copy)
            StopCopy(actor);
    }
}
} // namespace Coop::Native
