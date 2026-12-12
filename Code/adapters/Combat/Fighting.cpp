#include <Actor.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Combat/Fighting.h>
#include <algorithm>

namespace Coop::Native
{
bool Fighting::Body::Player() const
{
    return side == CombatSide::Here || side == CombatSide::OtherPlayer;
}

const Fighting::Body* Fighting::View::Find(const Actor* apActor) const
{
    const auto it = identities.find(apActor);
    if (it == identities.end())
        return nullptr;
    const auto row = actors.find(it->second);
    return row != actors.end() && row->second.form == apActor->formID ? &row->second : nullptr;
}

Reference Fighting::View::Resolve(ActorLife aBody) const
{
    const auto it = actors.find(aBody.actor);
    if (it == actors.end() || it->second.life != aBody)
        return {};
    const auto& row = it->second;
    return Reference(row.handle, row.identity, row.form);
}

void Fighting::Publish(std::shared_ptr<CombatCallbacks> aInput, const CopyView& aActors,
                       std::span<const ActorSource> aSources, const Opponents& aEnemies, uint64_t aNow)
{
    if (m_input && m_input != aInput)
        return;
    if (!m_input)
    {
        m_input = aInput;
        m_state.store(State::Publishing);
    }
    const auto current = m_jobs.Read();
    if (!current || !m_canAct())
        return;
    m_now.store(aNow, std::memory_order_relaxed);
    Listen(true);
    m_rows.clear();
    const auto bind = [&](Actor* apActor, ActorLife aBody, CombatSide aSide) {
        if (!apActor || apActor->IsDeleted())
            return;
        const auto handle = apActor->GetHandle().handle.iBits;
        if (handle == *TESObjectREFR::GetNullHandle())
            return;
        const auto* mount =
            aSide == CombatSide::Here || aSide == CombatSide::OtherPlayer ? apActor->GetRiddenMount() : nullptr;
        const auto record = aActors.actors.find(aBody.actor);
        const bool dead = record != aActors.actors.end() && record->second.record.actor.state.dead;
        m_rows.push_back({aBody, aSide, apActor, apActor->formID, dead, mount ? mount->formID : 0, handle,
                          apActor->currentProcess});
    };
    for (const auto& source : aSources)
    {
        if (!source.handle && source.body != aActors.local)
            continue;
        const Reference ref(source);
        bind(ref.Get(), source.body, source.body == aActors.local ? CombatSide::Here : CombatSide::Npc);
    }
    for (const auto& [id, row] : aActors.actors)
    {
        if (!row.binding || row.binding->world != aActors.world || row.binding->body != row.record.actor.body)
            continue;
        const auto ref = m_copies.Resolve(*row.binding);
        bind(ref.Get(), row.binding->body, row.record.player ? CombatSide::OtherPlayer : CombatSide::NpcCopy);
    }
    if (current->input == aInput && current->actors.size() == m_rows.size() && current->opponents == aEnemies &&
        std::ranges::all_of(m_rows, [&](const Body& aRow) {
            const auto it = current->actors.find(aRow.life.actor);
            return it != current->actors.end() && it->second == aRow;
        }))
        return;
    auto next = std::make_shared<View>();
    next->world = aActors.world;
    next->input = std::move(aInput);
    next->opponents = aEnemies;
    for (const auto& row : m_rows)
    {
        next->actors.emplace(row.life.actor, row);
        next->identities.emplace(row.identity, row.life.actor);
        if (row.side == CombatSide::NpcCopy || row.side == CombatSide::OtherPlayer)
            next->copies.insert(row.handle);
    }
    std::erase_if(m_held, [&](const auto& aRow) {
        const auto it = next->actors.find(aRow.first);
        return it == next->actors.end() || it->second.life != aRow.second.life ||
               it->second.handle != aRow.second.handle;
    });
    m_jobs.Publish(std::move(next));
    m_riders.store(std::ranges::count_if(m_rows, [](const Body& aBody) { return aBody.mount != 0; }) >= 2);
    m_hostility.store(std::ranges::any_of(aEnemies, [](const auto& aRow) { return aRow.second.hostile; }));
    auto expected = State::Publishing;
    m_state.compare_exchange_strong(expected, State::Ready);
}

void Fighting::DetachJobs()
{
    // An overlapping first publication must not enable callbacks after withdrawal.
    if (m_state.load() != State::Idle)
    {
        m_state.store(State::Detached);
        m_jobs.Detach();
    }
}

void Fighting::Clear(const CombatCallbacks& aInput)
{
    if (m_input.get() != &aInput)
        return;
    const auto view = Read();
    m_state.store(State::Idle);
    m_jobs.Detach();
    m_hostility.store(false);
    m_riders.store(false);
    if (view)
        Release(*view);
    Listen(false);
    m_held.clear();
    m_input.reset();
    m_jobs.Reset();
}
} // namespace Coop::Native
