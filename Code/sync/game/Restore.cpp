#include <Messages/ArrivalMessages.h>
#include <game/Game.h>
#include <join/rules/JoinFailure.h>
#include <join/rules/Restore.h>
#include <join/rules/Seats.h>

namespace Coop
{
void Game::ReplaceGuest(WorldId aWorld, ActorLife aLocal)
{
    auto fresh = std::make_unique<Live>(aWorld, m_live->session.Local(), m_hostId, aLocal, m_ports);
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
    if (!m_load.CanFollow(m_live->session, aReload, m_live->copies.View(loop).local))
        return;
    ReplaceGuest(aReload.world, aReload.body);
    m_load.AwaitImage(m_live->session, aReload.body);
}

void Game::LeaveWorld(Live& aNext, const CharacterRoster& aRoster)
{
    // Deliver only the transition on the old connection. New packets wait for the new-world acknowledgement.
    static_cast<void>(m_live->session.Outgoing());
    HostOutput previous(m_live->session);
    if (m_live->host)
        for (const auto& [player, visitor] : m_live->host->visits.visitors)
        {
            const auto result = OnHostReload(visitor.path, aRoster.contains(player));
            if (result.refusal)
                previous.Reject(player, MessageFrom<NotifyEntry>({visitor.status.key, *result.refusal}));
            if (result.alert)
                aNext.tools.Refuse(InterruptedJoinNotice());
        }
    for (const auto& [player, record] : aRoster)
        if (player != m_hostId)
            previous.SendTo(player, MessageFrom<NotifyReload>({aNext.session.World(), record.body}));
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
    if (!Seats{*next}.OpenHost(aLocal, apLoaded))
        return false;
    for (const auto& [player, _] : guests)
        if (!next->session.Reserve(player))
            return false;

    LeaveWorld(*next, guests);
    m_cleanup = CopyCleanup::RetireSurvivors;
    Adopt(std::move(next));
    // A reset can leave an empty row even before the new host's first journal scan.
    auto loaded = m_ports.saves->LoadedWorld();
    for (const auto quest : loaded.resetQuests)
        JournalInput()->Changed(quest);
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
            visits.Leave(player, EntryPhase::Failed);
            continue;
        }
        visitor.selected = std::move(returning.mapped());
        // A carried character and its reward count must survive a save or disconnect before Ready.
        retained.try_emplace(visitor.selected.id, visitor.selected);
        batch.guests.try_emplace(player);
    }
    if (!batch.guests.empty())
    {
        if (loaded.world)
        {
            if (auto bindings = WorldBindings(aLocal.bag, apLoaded, loaded.playerTransfer))
            {
                batch.loaded = std::move(loaded.world);
                batch.loadedBindings = std::move(*bindings);
                m_live->host->RememberStory(batch, loaded.screenImages);
            }
        }
        visits.capture = std::move(batch);
    }
    return true;
}
} // namespace Coop
