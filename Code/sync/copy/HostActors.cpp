#include <Messages/CopyMessages.h>
#include <copy/HostActors.h>
#include <copy/rules/Attributes.h>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <core/Lookup.h>

namespace Coop
{
const ActorRole* HostActors::Role(SubjectId aId) const
{
    return Find(m_roles, aId);
}

bool HostActors::Retired(ActorLife aBody) const
{
    return m_retired.contains({aBody.actor, aBody.life});
}

bool HostActors::CanJoin(ActorLife aBody) const
{
    return CanRegister(Role(aBody.actor), aBody, Retired(aBody));
}

void HostActors::Join(PlayerId aPlayer, ActorLife aBody, bool aAlive, bool aHasImage)
{
    m_roles[aBody.actor] = {aBody, aPlayer, true, aAlive};
    m_players[aPlayer] = aBody;
    if (!aHasImage)
        WriteSnapshot(aPlayer);
    // The native arrival image contains actor reports. These live values also go to image arrivals.
    for (const auto& [id, values] : m_values)
        m_out.SendTo(aPlayer, MessageFrom<NotifyAttributes>({m_actors.at(id).actor.body, values}));
    for (const auto& [id, membership] : m_factions)
        m_out.SendTo(aPlayer, MessageFrom<NotifyActorFactions>(membership));
    // Join creates the player's first role. SetPlayer rejects a player without that role.
    // Both run on the host's serial thread, so no later life can precede this snapshot on the reliable lane.
    if (aPlayer != m_host)
        m_out.SendTo(aPlayer, MessageFrom<NotifyPlayerLife>(aBody));
}

std::optional<PlayerChange> HostActors::SetPlayer(PlayerId aPlayer, ActorLife aBody, bool aAlive)
{
    PlayerChange change;
    const auto* role = Find(m_roles, aBody.actor);
    switch (DecideLife(role, aPlayer, aBody, aAlive, Retired(aBody)))
    {
    case LifeStep::Reject:
        return {};
    case LifeStep::Replace:
        change.retired = m_players.at(aPlayer);
        Retire(m_players.at(aPlayer));
        m_players[aPlayer] = aBody;
        m_roles[aBody.actor] = {aBody, aPlayer, true, aAlive};
        m_out.SendTo(aPlayer, MessageFrom<NotifyPlayerLife>(aBody));
        break;
    case LifeStep::Retain:
        if (!aAlive)
            change.stopped = aBody;
        m_roles.at(aBody.actor).alive = aAlive;
        if (auto* row = Find(m_actors, aBody.actor))
        {
            row->actor.state.dead = !aAlive;
            m_out.Publish(MessageFrom<NotifyActorRecord>(*row));
        }
        break;
    }
    return change;
}

void HostActors::Died(ActorLife aBody)
{
    auto* role = Find(m_roles, aBody.actor);
    if (!role || role->body != aBody)
        return;
    role->alive = false;
    if (auto* row = Find(m_actors, aBody.actor))
    {
        row->actor.state.dead = true;
        row->actor.state.raised = false;
        row->actor.state.health.current = 0;
        m_out.Publish(MessageFrom<NotifyActorRecord>(*row));
    }
}

void HostActors::Retire(ActorLife aBody, const NpcDeparture& aDeparture)
{
    m_roles.erase(aBody.actor);
    m_actors.erase(aBody.actor);
    m_values.erase(aBody.actor);
    m_factions.erase(aBody.actor);
    m_retired.emplace(aBody.actor, aBody.life);
    m_out.Publish(MessageFrom<NotifyRetireActor>({aBody, aDeparture}));
}

std::optional<ActorLife> HostActors::Leave(PlayerId aPlayer)
{
    const auto entry = m_players.extract(aPlayer);
    if (entry.empty())
        return {};
    Retire(entry.mapped());
    return entry.mapped();
}

std::optional<ActorLife> HostActors::OnRequest(PlayerId aSender, const RequestMessage& aMessage)
{
    if (const auto* ask = MessageAs<RequestNpcRefresh>(aMessage))
    {
        // The NPC owner is always this host, even while a guest drives its movement.
        const auto* record = Record(ask->actor);
        if (CanRefreshNpc(record, *ask))
            m_out.SendTo(aSender, MessageFrom<NotifyActorRecord>(*record));
        return {};
    }
    if (const auto* report = MessageAs<RequestActorReport>(aMessage))
    {
        const auto body = report->body;
        if (auto result = DecideActorReport(m_host, aSender, Role(body.actor), *report, Retired(body)))
        {
            m_roles[body.actor] = {body, result->owner, result->player, !result->actor.state.dead};
            m_actors[body.actor] = *result;
            m_out.Publish(MessageFrom<NotifyActorRecord>(*result));
        }
    }
    if (const auto* change = MessageAs<RequestAttributes>(aMessage);
        change && Record(change->body.actor) && AcceptValues(aSender, Role(change->body.actor), *change))
    {
        MergeValues(m_values[change->body.actor], change->values);
        m_out.Broadcast(MessageFrom<NotifyAttributes>(*change), aSender);
    }
    if (const auto* membership = MessageAs<RequestActorFactions>(aMessage);
        membership && Record(membership->body.actor) && AcceptFactions(aSender, Role(membership->body.actor), *membership))
    {
        auto& current = m_factions[membership->body.actor];
        if (current != *membership)
        {
            current = *membership;
            m_out.Broadcast(MessageFrom<NotifyActorFactions>(current), aSender);
        }
    }
    if (const auto* body = MessageAs<RequestRetireActor>(aMessage);
        body && CanRetire(m_host, aSender, Role(body->actor), *body))
    {
        Retire(*body, LastKnownPlace(*body, body->departure));
        return *body;
    }
    return {};
}

const ActorRecord* HostActors::Record(SubjectId aId) const
{
    return Find(m_actors, aId);
}

std::vector<ActorRecord> HostActors::Snapshot() const
{
    std::vector<ActorRecord> rows;
    rows.reserve(m_actors.size());
    for (const auto& [id, row] : m_actors)
        rows.push_back(row);
    return rows;
}

void HostActors::WriteSnapshot(PlayerId aRecipient)
{
    for (const auto& [id, row] : m_actors)
        m_out.SendTo(aRecipient, MessageFrom<NotifyActorRecord>(row));
}
} // namespace Coop
