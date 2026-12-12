#include <Messages/ArrivalMessages.h>
#include <Messages/CopyMessages.h>
#include <game/Game.h>
#include <join/rules/Arrival.h>
#include <join/rules/Equipment.h>
#include <join/rules/Restore.h>

namespace Coop
{
bool Game::Load(WorldId aNext, NativeSave aFiles)
{
    if (!m_live->host || !m_live->host->visits.playing.contains(m_hostId))
        return false;
    CharacterRoster playing;
    for (const auto player : m_live->host->inventory.JoinOrder())
        playing.emplace(player, m_live->host->Current(player));
    return m_load.Request(m_live->session, aNext, std::move(aFiles), playing);
}

void Game::Replace(WorldId aWorld, ActorLife aLocal)
{
    auto fresh = std::make_unique<Live>(aWorld, m_live->session.Local(), m_hostId, aLocal, m_ports);
    m_live->Shutdown();
    fresh->session.ContinueConnections(m_live->session);
    fresh->session.SetPlaying(false);
    m_live.swap(fresh);
    m_load.Replaced(aWorld);
}

void Game::Reload(const Coop::Reload& aReload)
{
    if (m_live->host || !m_load.CanEnter(aReload.world))
        return;
    Replace(aReload.world, aReload.body);
    m_load.AwaitImage(m_live->session);
}

void Game::Host::RestoreBody(const Visitor& aVisitor)
{
    const auto* role = actors.Role(aVisitor.selected.body.actor);
    if (!role || role->body != aVisitor.selected.body)
        return;
    if (aVisitor.body.appearance)
        static_cast<void>(actors.OnRequest(role->owner, MessageFrom<RequestActorReport>(*aVisitor.body.appearance)));
    if (aVisitor.body.position)
        motion.Restore(*role, *aVisitor.body.position);
    if (aVisitor.body.graph)
        graphs.Restore(*role, *aVisitor.body.graph);
}

void Game::LeaveWorld(WorldId aNext, const std::map<PlayerId, Visitor>& aRoster)
{
    // Deliver only the transition on the old connection. New packets wait for the new-world acknowledgement.
    static_cast<void>(m_live->session.Outgoing());
    HostOutput previous(m_live->session);
    for (const auto& [player, visitor] : m_live->host->visits.visitors)
        previous.Reject(player, MessageFrom<NotifyEntry>({visitor.status.key, EntryPhase::Failed}));
    for (const auto& [player, visitor] : aRoster)
        if (player != m_hostId)
            previous.SendTo(player, MessageFrom<NotifyReload>({aNext, visitor.selected.body}));
    m_load.Depart(m_live->session);
}

bool Game::ResumeHost(WorldId aNext, const Character& aLocal, const WorldSave* apLoaded)
{
    if (!m_live->host || !m_ports.saves || !m_load.CanEnter(aNext))
        return false;
    auto& previous = *m_live->host;
    CharacterRoster guests;
    for (const auto player : previous.inventory.JoinOrder())
        if (player != m_hostId)
            guests.emplace(player, previous.Current(player));
    auto following = FollowHost(apLoaded, aLocal, guests, static_cast<StoryId>(aNext));
    if (!following)
        return false;

    std::map<PlayerId, Visitor> roster;
    for (auto& [player, selected] : *following)
        roster[player].selected = std::move(selected);
    LeaveWorld(aNext, roster);
    Replace(aNext, aLocal.body);
    if (!OpenHost(aLocal, apLoaded))
        return false;
    m_live->session.SetPlaying(true);
    if (roster.empty())
        return true;

    // The file chosen by the host may have no co-save at all. Capture the running world
    // once after the load, with the same projection and readiness checks as a normal join.
    auto& visits = m_live->host->visits;
    const SaveKey key{World(), HostOutput(m_live->session).NewAction()};
    visits.capture = Capture{key, m_now};
    for (auto& [player, visitor] : roster)
    {
        if (!m_live->session.Reserve(player))
            return false;
        visitor.status = {key, EntryPhase::Waiting};
        visitor.since = m_now;
        visitor.awaitingWorld = true;
        visits.capture->guests.try_emplace(player);
        visits.visitors.emplace(player, std::move(visitor));
    }
    return true;
}

void Game::ReplaceHost(Host& aPrevious, const LoadJob& aJob)
{
    const auto& saved = aJob.records;
    std::map<CharacterId, Character> retained;
    for (const auto& character : saved.characters)
        retained.emplace(character.id, character);
    std::map<PlayerId, Visitor> roster;
    // A member may have left during the load. No one else can enter while paused.
    for (const auto player : aPrevious.inventory.JoinOrder())
    {
        const auto& selected = aJob.roster.at(player);
        auto& returning = roster[player];
        returning.selected = selected;
        if (player != m_hostId)
        {
            auto bag = ArrivalBag(selected.bag, aJob.roster.at(m_hostId).bag, retained.contains(selected.id));
            if (!bag)
                return m_load.Fail();
            returning.selected.bag = std::move(*bag);
        }
        returning.body =
            PlaceOnLoad(saved, selected, aPrevious.actors.Record(selected.body.actor), aJob.roster.at(m_hostId));
        retained[selected.id] = returning.selected;
    }

    LeaveWorld(aJob.destination, roster);

    const auto& local = roster.at(m_hostId);
    Replace(aJob.destination, local.selected.body);
    if (!m_live->host)
        return m_load.Fail();
    auto& host = *m_live->host;
    host.visits.story = saved.story;
    host.visits.rewards = saved.rewards;
    host.visits.offline = std::move(retained);
    if (!Join(m_hostId, {local.selected.body, local.selected.alive}, local.selected.bag, local.selected.id))
        return m_load.Fail();
    m_load.Install(local.selected, m_now);
    host.RestoreBody(local);
    for (const auto& actor : saved.actors)
        if (!actor.player)
            static_cast<void>(host.actors.OnRequest(m_hostId, MessageFrom<RequestActorReport>(actor.actor)));
    host.inventory.Restore(loop, saved.inventory);
    for (const auto& track : saved.motion)
    {
        const auto* role = host.actors.Role(track.latest.body.actor);
        if (role && !role->player)
            host.motion.Restore(*role, track);
    }
    for (const auto& point : saved.graphs)
    {
        const auto* role = host.actors.Role(point.next.stream.body.actor);
        if (role && !role->player)
            host.graphs.Restore(*role, point);
    }

    if (roster.size() == 1)
        return;
    const auto restored = host.Snapshot(saved.key);
    for (auto& [player, visitor] : roster)
    {
        if (player == m_hostId || !m_live->session.Reserve(player))
            continue;
        const SaveKey key{World(), HostOutput(m_live->session).NewAction()};
        visitor.status = {key, EntryPhase::Waiting};
        visitor.since = m_now;
        visitor.awaitingWorld = true;
        auto& staged = host.visits.visitors[player] = std::move(visitor);
        const auto projection = ForGuest(restored, staged.selected, key);
        if (auto stream = PrepareImage(aJob.files, projection))
        {
            staged.stream = std::move(*stream);
            m_live->session.Retain(player);
        }
        else
            host.visits.Reject(player, EntryPhase::Failed);
    }
}
} // namespace Coop
