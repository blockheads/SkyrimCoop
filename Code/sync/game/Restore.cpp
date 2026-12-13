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
    if (!m_live->host || !m_live->host->visits.Playing(m_hostId))
        return false;
    const auto& host = *m_live->host;
    auto playing = host.visits.Following();
    for (const auto player : m_live->host->inventory.JoinOrder())
        playing.emplace(player, m_live->host->Current(player));
    if (!m_load.Request(m_live->session, aNext, std::move(aFiles), playing,
                        {host.Wiped(), &host.visits.waiting}))
        return false;
    m_live->mounts.Suspend(loop);
    m_live->host->time.Interrupt(loop);
    m_live->kills.RefreshInput(loop);
    return true;
}

void Game::Replace(WorldId aWorld, ActorLife aLocal)
{
    const auto difficulty = m_live->host ? m_live->host->tools.Difficulty() : std::nullopt;
    auto fresh = std::make_unique<Live>(aWorld, m_live->session.Local(), m_hostId, aLocal, m_ports, difficulty);
    fresh->session.SetPlaying(false);
    fresh->kills.RefreshInput(loop);
    Adopt(std::move(fresh));
}

void Game::Adopt(std::unique_ptr<Live> aFresh)
{
    m_live->Shutdown(m_cleanup != CopyCleanup::Leave);
    aFresh->session.ContinueConnections(m_live->session);
    if (aFresh->host && m_live->host)
        aFresh->host->visits.waiting = std::move(m_live->host->visits.waiting);
    m_live.swap(aFresh);
    m_load.Replaced(World());
}

void Game::Reload(const Coop::Reload& aReload)
{
    if (m_live->host || !m_load.CanEnter(aReload.world) || aReload.body != m_live->copies.View(loop).local)
        return;
    Replace(aReload.world, aReload.body);
    m_load.AwaitImage(m_live->session, aReload.body);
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

void Game::LeaveWorld(WorldId aNext, const CharacterRoster& aRoster)
{
    // Deliver only the transition on the old connection. New packets wait for the new-world acknowledgement.
    static_cast<void>(m_live->session.Outgoing());
    HostOutput previous(m_live->session);
    if (m_live->host)
        for (const auto& [player, visitor] : m_live->host->visits.visitors)
            if (!aRoster.contains(player))
                previous.Reject(player, MessageFrom<NotifyEntry>({visitor.status.key, EntryPhase::Failed}));
    for (const auto& [player, record] : aRoster)
        if (player != m_hostId)
            previous.SendTo(player, MessageFrom<NotifyReload>({aNext, record.body}));
    m_load.Depart(m_live->session);
}

bool Game::ResumeHost(WorldId aNext, const Character& aLocal, const WorldSave* apLoaded)
{
    if (!m_live->host || !m_ports.saves || !m_load.CanEnter(aNext))
        return false;
    const auto& previous = *m_live->host;
    auto guests = previous.visits.Following();
    for (const auto player : previous.inventory.JoinOrder())
        if (player != m_hostId)
            guests.emplace(player, previous.Current(player));
    auto following = FollowHost(apLoaded, aLocal, guests, static_cast<StoryId>(aNext),
                                {previous.Wiped(), &previous.visits.waiting});
    if (!following)
        return false;

    // Prepare all reservations before the old world sends the first transition.
    auto next = std::make_unique<Live>(aNext, m_hostId, m_hostId, aLocal.body, m_ports, previous.tools.Difficulty());
    if (!next->OpenHost(aLocal, apLoaded))
        return false;
    for (const auto& [player, _] : guests)
        if (!next->session.Reserve(player))
            return false;

    LeaveWorld(aNext, guests);
    m_cleanup = CopyCleanup::RetireSurvivors;
    Adopt(std::move(next));
    if (guests.empty() || !m_live->host)
        return true;

    // Capture the running world once after the load. A failed selection cannot block other guests.
    auto& visits = m_live->host->visits;
    auto& retained = visits.records.Edit().offline;
    HostOutput out(m_live->session);
    const SaveKey key{World(), out.NewAction()};
    // The last update ran before Skyrim loaded. Start both waits on the first resumed update.
    Capture batch{key};
    for (const auto& [player, _] : guests)
    {
        auto& visitor = visits.visitors[player];
        visitor.status = {key, EntryPhase::Waiting};
        visitor.path = VisitPath::AwaitingWorld;
        const auto returning = following->extract(player);
        if (returning.empty())
        {
            visits.Reject(player, EntryPhase::Failed);
            continue;
        }
        visitor.selected = std::move(returning.mapped());
        // A carried character and its reward count must survive a save or disconnect before Ready.
        retained.try_emplace(visitor.selected.id, visitor.selected);
        batch.guests.try_emplace(player);
    }
    if (!batch.guests.empty())
    {
        batch.loaded = m_ports.saves->LoadedWorld();
        visits.capture = std::move(batch);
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
    for (const auto& [player, selected] : aJob.roster)
    {
        if (!HasSeat(player))
            continue;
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

    LeaveWorld(aJob.destination, aJob.roster);

    const auto& local = roster.at(m_hostId);
    Replace(aJob.destination, local.selected.body);
    if (!m_live->host)
        return m_load.Fail();
    auto& host = *m_live->host;
    host.visits.records.Edit() = {saved.story, saved.rewards, std::move(retained)};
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

    host.physics.Restore(saved.bodies);
    host.followers.Restore(saved);
    if (roster.size() == 1)
        return;
    const auto restored = host.Snapshot(saved.key);
    const auto image = ShareWorld(aJob.files);
    m_ports.library->Keep(image);
    for (auto& [player, visitor] : roster)
    {
        if (player == m_hostId || !m_live->session.Reserve(player))
            continue;
        const SaveKey key{World(), HostOutput(m_live->session).NewAction()};
        visitor.status = {key, EntryPhase::Waiting};
        visitor.since = m_now;
        visitor.path = VisitPath::AwaitingWorld;
        auto& staged = host.visits.visitors[player] = std::move(visitor);
        auto projection = ForGuest(restored, staged.selected, key);
        projection.bodies = host.physics.PendingRests();
        if (image && ValidSave(projection))
        {
            staged.target = {image, WriteRecords(projection)};
            m_live->session.Retain(player);
        }
        else
            host.visits.Reject(player, EntryPhase::Failed);
    }
}
} // namespace Coop
