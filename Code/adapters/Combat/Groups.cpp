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
    StartLock() : holding(s_holding, true)
    {
        POINTER_SKYRIMSE(volatile long, spin, 403935);
        lock = spin.Get();
        while (_InterlockedCompareExchange(lock, 1, 0) != 0)
            Sleep(0);
    }
    ~StartLock()
    {
        _InterlockedExchange(lock, 0);
    }
    NO_COPY_MOVE(StartLock);
    ScopedSet<bool> holding;
    volatile long* lock{};
};

CombatGroup* Group(const Actor& aActor)
{
    return aActor.pCombatController ? aActor.pCombatController->pCombatGroup : nullptr;
}

std::vector<uint32_t> Targets(CombatGroup& aGroup)
{
    std::vector<uint32_t> result;
    const BSReadLockGuard read(aGroup.lock);
    for (const auto& target : aGroup.targets)
        result.push_back(target.targetHandle);
    return result;
}

void Stop(Actor* apActor)
{
    ENGINE_FUNCTION(stop, 38566);
    stop(apActor);
}
} // namespace

bool Fighting::Copy(Actor* apActor) const
{
    return !s_holding && m_copies.Mode(apActor) != ActorMode::Local;
}

bool Fighting::Held(CombatGroup* apGroup) const
{
    const auto view = m_jobs.Read();
    if (!view || !view->input || !apGroup)
        return false;
    const BSReadLockGuard guard(apGroup->lock);
    if (!apGroup->members.length)
        return false;
    for (const auto& member : apGroup->members)
    {
        const auto handle = member.hMember.handle.iBits;
        const auto it =
            std::ranges::find_if(view->actors, [&](const auto& aRow) { return aRow.second.handle == handle; });
        if (it == view->actors.end() ||
            (it->second.side != CombatSide::NpcCopy && it->second.side != CombatSide::OtherPlayer))
            return false;
    }
    return true;
}

bool Fighting::Update(Actor* apActor) const
{
    if (m_copies.Mode(apActor) == ActorMode::Local)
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
    const auto view = m_jobs.Read();
    const auto* other = view ? view->Find(apOther) : nullptr;
    if (other && other->side == CombatSide::OtherPlayer && aFlags == 0xFF)
        aFlags = 0;
    return apReal(apActor, apOther, aAggression, aFlags);
}

std::optional<Fight> Fighting::Observe(ActorLife aActor) const
{
    const auto view = m_jobs.Read();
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
    for (const auto handle : Targets(*group))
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

void Fighting::Present(PlayerId aOwner, const Fight& aFight)
{
    const auto view = m_jobs.Read();
    if (!view || !m_canAct())
        return;
    const auto copy = view->Resolve(aFight.body);
    auto* actor = copy.Get();
    if (!actor || !actor->parentCell || m_copies.Mode(actor) != ActorMode::Copy)
        return;
    const auto id = aFight.body.actor;
    const auto it = m_held.find(id);
    if (!aFight.group && !actor->pCombatController)
    {
        m_held.erase(id);
        return;
    }
    POINTER_SKYRIMSE(CombatManager*, manager, 405246);
    auto* service = *manager.Get();
    if (!service)
        return;
    const auto key = aFight.group ? (static_cast<uint64_t>(aOwner) << 32) | *aFight.group : 0;
    const auto held = it == m_held.end() ? 0 : it->second.group;
    const auto target = view->Resolve(aFight.target);
    const auto first = [&]() -> Reference {
        if (target.Get())
            return view->Resolve(aFight.target);
        for (const auto body : aFight.enemies)
        {
            const auto ref = view->Resolve(body);
            if (ref.Get())
                return view->Resolve(body);
        }
        return {};
    }();
    const auto member = [&]() -> Reference {
        for (const auto& [other, holder] : m_held)
            if (id != other && key == holder.group)
            {
                const auto ref = view->Resolve(holder.life);
                if (ref.Get() && Group(*ref.Get()))
                    return view->Resolve(holder.life);
            }
        return {};
    }();
    ENGINE_FUNCTION(start, 46873);
    ENGINE_FUNCTION(join, 46874);
    ENGINE_FUNCTION(empty, 46899);
    ENGINE_FUNCTION(remove, 44705);
    {
        const StartLock lock;
        auto* shared = member.Get() ? Group(*member.Get()) : nullptr;
        const auto step = [&](uint64_t aPrevious) {
            return CombatCallbacks::Group(key, aPrevious, actor->pCombatController != nullptr, shared != nullptr,
                                          first.Get() != nullptr, aFight.state != 0);
        };
        auto action = step(held);
        if (action == GroupStep::Stop)
        {
            Stop(actor);
            m_held.erase(id);
            action = step(0);
        }
        if (!key || action == GroupStep::Stop)
            return;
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
        if (!group)
            return;
        m_held[id] = {aFight.body, actor->GetHandle().handle.iBits, key};
        auto previous = Targets(*group);
        for (const auto body : aFight.enemies)
        {
            const auto enemy = view->Resolve(body);
            if (enemy.Get() && !std::erase(previous, enemy.Get()->GetHandle().handle.iBits))
                start(service, actor, enemy.Get());
        }
        const BSWriteLockGuard write(group->lock);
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
}

void Fighting::Release(const View& aView)
{
    for (const auto& [id, holder] : m_held)
    {
        const auto ref = aView.Resolve(holder.life);
        if (auto* actor = ref.Get(); actor && actor->pCombatController && m_copies.Mode(actor) == ActorMode::Copy)
        {
            const StartLock lock;
            Stop(actor);
        }
    }
}
} // namespace Coop::Native
