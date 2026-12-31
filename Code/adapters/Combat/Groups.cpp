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

// Whom to start the fight with.
ActorLife FirstEnemy(const Fighting::View& aView, const Fight& aFight)
{
    const auto target = aView.Resolve(aFight.target);
    if (target.Get())
        return aFight.target;
    for (const auto body : aFight.enemies)
    {
        const auto enemy = aView.Resolve(body);
        if (enemy.Get())
            return body;
    }
    return {};
}

CombatController* EnterGroup(GroupStep aStep, CombatManager* apManager, Actor* apActor, Actor* apEnemy,
                             CombatGroup* apShared)
{
    ENGINE_FUNCTION(start, 46873);
    ENGINE_FUNCTION(join, 46874);
    ENGINE_FUNCTION(empty, 46899);
    switch (aStep)
    {
    case GroupStep::Start:
        return start(apManager, apActor, apEnemy);
    case GroupStep::Join:
        return join(apManager, apActor, apShared);
    case GroupStep::Empty:
        if (auto* group = empty(apManager))
            return join(apManager, apActor, group);
        return nullptr;
    default:
        return nullptr;
    }
}

// The copy's group fights whom its owner's does.
void WriteEnemies(const Fighting::View& aView, const Fight& aFight, CombatManager* apManager, Actor* apActor,
                  CombatGroup* apGroup)
{
    ENGINE_FUNCTION(start, 46873);
    ENGINE_FUNCTION(remove, 44705);
    std::vector<uint32_t> previous;
    for (const auto& entry : apGroup->targets)
        previous.push_back(entry.targetHandle);
    for (const auto body : aFight.enemies)
    {
        const auto enemy = aView.Resolve(body);
        if (enemy.Get() && !std::erase(previous, enemy.Get()->GetHandle().handle.iBits))
            start(apManager, apActor, enemy.Get());
    }
    for (const auto handle : previous)
    {
        const Reference enemy(handle);
        if (enemy.Get())
            remove(apGroup, enemy.Get());
    }
    apGroup->searchState = aFight.state == 2 ? 1 : 0;
}
} // namespace

void Fighting::Stop(Actor* apActor, Engine::SignatureOf<38566>* apReal) const
{
    if (!Active() || s_holding || !apActor->pCombatController)
        return apReal(apActor);
    const auto view = Read();
    const auto* row = view ? view->Find(apActor) : nullptr;
    apReal(apActor);
    if (row && (row->side == CombatSide::OtherPlayer || row->side == CombatSide::NpcCopy))
        view->input->Stopped(row->life);
}

bool Fighting::Held(Actor* apActor) const
{
    return Active() && !s_holding && m_copies.Mode(apActor) != ActorMode::Local;
}

bool Fighting::Held(CombatGroup* apGroup) const
{
    const auto view = Read();
    if (!view || view->copies.empty() || !apGroup)
        return false;
    const BSReadLockGuard guard(apGroup->lock);
    if (!apGroup->members.length)
        return false;
    for (const auto& member : apGroup->members)
    {
        const auto handle = member.hMember.handle.iBits;
        if (!view->copies.contains(handle))
            return false;
    }
    return true;
}

bool Fighting::Update(Actor* apActor) const
{
    if (!Active() || m_copies.Mode(apActor) == ActorMode::Local)
        return false;
    if (!(apActor->formFlags & 0x200000))
    {
        ENGINE_FUNCTION(search, 37273);
        search(apActor);
    }
    return true;
}

bool Fighting::Attack(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags,
                      Engine::SignatureOf<37534>* apReal) const
{
    if (s_holding || Hostile(apActor, apOther))
        return true;
    // 0xFF treats a non-player's own list of foes as evidence against it.
    // A player's mirrored list must not start a reciprocal fight.
    if (aFlags == 0xFF)
    {
        const auto view = Read();
        const auto* other = view ? view->Find(apOther) : nullptr;
        if (other && other->side == CombatSide::OtherPlayer)
            aFlags = 0;
    }
    return apReal(apActor, apOther, aAggression, aFlags);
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

ActorLife Fighting::Comrade(const View& aView, SubjectId aActor, uint64_t aGroup) const
{
    for (const auto& [other, holder] : m_held)
        if (aActor != other && aGroup == holder.group)
        {
            const auto ref = aView.Resolve(holder.life);
            if (ref.Get() && Group(*ref.Get()))
                return holder.life;
        }
    return {};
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
    if (!aFight.group && !actor->pCombatController)
    {
        m_held.erase(id);
        return true;
    }
    auto* manager = CombatManager::Get();
    if (!manager)
        return false;
    const auto key = aFight.group ? (static_cast<uint64_t>(aOwner) << 32) | *aFight.group : 0;
    const auto it = m_held.find(id);
    const auto held = it == m_held.end() ? 0 : it->second.group;
    const auto first = view->Resolve(FirstEnemy(*view, aFight));
    const auto member = view->Resolve(Comrade(*view, id, key));
    const auto step = [&] {
        return CombatCallbacks::Group(key, held, actor->pCombatController != nullptr,
                                      member.Get() && Group(*member.Get()), first.Get() != nullptr, aFight.state != 0);
    };
    if (step() == GroupStep::Stop)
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
        const auto action = step();
        if (action == GroupStep::Stop)
            return false;
        auto* shared = member.Get() ? Group(*member.Get()) : nullptr;
        auto* existing = action == GroupStep::Join ? shared : Group(*actor);
        GroupWrite write;
        if (existing && !write.Acquire(existing))
            return false;
        auto* controller = EnterGroup(action, manager, actor, first.Get(), shared);
        if (controller && !actor->pCombatController)
            actor->pCombatController = controller;
        auto* group = Group(*actor);
        // A native refusal can leave a member without a controller. Do not
        // create a second group on a timer. Wait for a new owner observation.
        if (!group)
            return true;
        m_held[id] = {aFight.body, actor->GetHandle().handle.iBits, key};
        if (existing ? existing != group : !write.Acquire(group))
            return false;
        WriteEnemies(*view, aFight, manager, actor, group);
    }
    if (auto* controller = actor->pCombatController)
    {
        const auto target = view->Resolve(aFight.target);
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
