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
    const auto& row = actors.at(it->second);
    return row.form == apActor->formID ? &row : nullptr;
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
    m_input = aInput;
    if (!m_jobs.Read() || !m_canAct())
        return;
    auto next = std::make_shared<View>();
    next->input = std::move(aInput);
    next->now = aNow;
    next->opponents = aEnemies;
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
        next->actors.emplace(aBody.actor,
                             Body{aBody, aSide, apActor, apActor->formID, dead, mount ? mount->formID : 0, handle});
        next->identities.emplace(apActor, aBody.actor);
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
    std::erase_if(m_held, [&](const auto& aRow) {
        const auto it = next->actors.find(aRow.first);
        return it == next->actors.end() || it->second.life != aRow.second.life ||
               it->second.handle != aRow.second.handle;
    });
    m_jobs.Publish(std::move(next));
}

void Fighting::DetachJobs()
{
    if (const auto view = m_jobs.Read(); view && view->input)
        m_jobs.Detach();
}

void Fighting::Clear(const CombatCallbacks& aInput)
{
    if (m_input.get() != &aInput)
        return;
    const auto view = m_jobs.Read();
    m_jobs.Detach();
    if (view)
        Release(*view);
    m_held.clear();
    m_input.reset();
    m_jobs.Reset();
}
} // namespace Coop::Native
