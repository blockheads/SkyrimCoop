#include <game/PlaySession.h>
#include <join/PartyArchive.h>

namespace Coop
{
uint16_t PlaySession::Host(uint64_t aAccount)
{
    if (!Idle())
        return 0;
    // A save loaded at boot belongs to solo play, even if this is the first frame of the listener.
    m_problem.clear();
    if (auto failure = CheckHosting(m_port.Pump(nullptr)); failure.reason != JoinReason::None)
    {
        m_problem = std::move(failure.message);
        return 0;
    }
    const auto saved = m_port.Archive().Open();
    const auto* records = saved ? &*saved : nullptr;
    auto host = m_port.ReadHost(aAccount, records);
    if (!host.player || host.world == WorldId{})
    {
        m_problem = DescribeFailure(JoinReason::HostFailed, host.problem).message;
        return 0;
    }
    const auto port =
        m_visit ? m_visit->Host(host.world, *host.player, records) : m_network.Host(host.world, *host.player, records);
    if (!port)
        return 0;
    m_account = aAccount;
    m_stage = Stage::Host;
    TrackHost(host.world, std::move(*host.player));
    Publish();
    return port;
}

void PlaySession::TrackHost(WorldId aWorld, Character aPlayer)
{
    m_port.BeginSaves(SaveMode::Host, aWorld);
    m_progress.Start(aWorld, std::move(aPlayer), m_port.ProgressSource().ProgressRevision());
    auto input = m_network.Callbacks();
    input->PublishLife(*m_network.Playing());
    input->playing = true;
    m_port.BindInput(std::move(input));
}

void PlaySession::Joining(uint64_t aAccount)
{
    if (m_stage != Stage::Idle)
        return;
    m_problem.clear();
    m_account = aAccount;
    m_stage = Stage::Choosing;
}

void PlaySession::Selected()
{
    if (m_stage != Stage::Choosing || Leaving())
        return;
    m_stage = Stage::Guest;
    m_port.BeginSaves(SaveMode::Guest, {});
}

void PlaySession::Hold()
{
    if (m_network.Held() || !m_network.HoldHost())
        return;
    m_lastHost.reset();
    m_port.BeginSaves(SaveMode::Host, {});
    m_port.BindInput(nullptr);
    m_progress = {};
    m_reading = false;
}

void PlaySession::Resume()
{
    const auto saved = m_port.Archive().Open();
    const auto* records = saved ? &*saved : nullptr;
    auto host = m_port.ReadHost(m_account, records);
    if (!host.player || host.world == WorldId{})
        return m_network.Close(DescribeFailure(JoinReason::HostResumeFailed));
    if (m_network.ResumeHost(host.world, *host.player, records))
        TrackHost(host.world, std::move(*host.player));
}

bool PlaySession::HostFrame(const PlayFrame& aFrame)
{
    const auto step = DecideHostLoad(aFrame, m_network.Held());
    switch (step)
    {
    case HostStep::Wait:
        return false;
    case HostStep::Refused:
        m_port.ClearRefusedLoad();
        m_port.Notify(LoadRefusalNotice());
        [[fallthrough]];
    case HostStep::Play:
        m_port.BeginSaves(SaveMode::Host, m_network.Playing()->World());
        break;
    case HostStep::Hold:
        Hold();
        break;
    case HostStep::Resume:
        Hold();
        Resume();
        break;
    case HostStep::LoadFailed:
    case HostStep::InvalidRecords:
        Hold();
        m_network.Close(
            DescribeFailure(step == HostStep::LoadFailed ? JoinReason::HostLoadFailed : JoinReason::HostResumeFailed));
        break;
    }
    return true;
}

void PlaySession::Service(uint64_t aNow)
{
    if (m_visit)
    {
        const auto events = m_visit->Update(aNow);
        // The last accepted invitation wins, including while the previous game closes.
        if (!events.joinRequests.empty())
            m_nextLobby = events.joinRequests.back();
    }
    else
        m_network.Update(aNow);
}

bool PlaySession::Publish()
{
    if (!m_network.Hosting() || m_network.Held())
        return false;
    auto records = m_port.Archive().Publish(*m_network.Playing(), Leaving());
    if (!records)
        return false;
    auto view = m_port.PublishSaves(std::move(records));
    if (!view)
        return false;
    m_lastHost = std::move(view);
    return true;
}

ProgressResult PlaySession::Capture(const PlayFrame& aFrame, ProgressBoundary aBoundary)
{
    if (!m_network.InParty() || !aFrame.ready || aFrame.mainMenu || aFrame.changingWorld || aFrame.transferring)
        return ProgressResult::Unavailable;
    auto& game = *m_network.Playing();
    if (m_stage == Stage::Guest)
    {
        if (auto player = m_port.TakeGuest())
        {
            m_port.BeginSaves(SaveMode::Guest, game.World());
            m_progress.Start(game.World(), std::move(*player), m_port.ProgressSource().ProgressRevision());
        }
    }
    if (aFrame.readingItems)
        return ProgressResult::Unavailable;
    return m_progress.Capture(game, m_port.ProgressSource(), m_network.Hosting(), aFrame.now, aBoundary);
}

void PlaySession::Leave(GuestDeparture aCause, uint64_t aNextLobby)
{
    if (!Idle() && !Leaving())
    {
        if (aNextLobby)
            m_nextLobby = aNextLobby;
        m_exit.cause = aCause;
        if (const auto input = m_network.Callbacks())
            input->playing = false;
    }
}

void PlaySession::LeaveParty(const PlayFrame& aFrame)
{
    if (m_network.Finishing())
        return Service(aFrame.now);
    const bool playing = m_network.InParty() && !m_network.Held() && !aFrame.changingWorld;
    if (!m_exit.hostWaitingSince)
    {
        const auto result = playing ? Capture(aFrame, ProgressBoundary::Exit) : ProgressResult::Unavailable;
        const bool guestExit = m_stage == Stage::Guest && m_exit.cause == GuestDeparture::Quit &&
                               (m_network.InParty() || m_progress.Active());
        if (guestExit && result != ProgressResult::Ready)
            m_port.Notify(ProgressNotice(result));
    }
    if (!playing)
        return Disconnect();

    // Flush the report on this frame's only network pass. A pending inventory edit still needs native frames.
    Service(aFrame.now);
    if (!m_network.Hosting())
    {
        if (m_exit.cause == GuestDeparture::Quit && m_network.InParty())
            return m_network.FinishGuest(aFrame.now);
        return Disconnect();
    }
    // Leaving has already disabled the chooser. Settle the VM before the last host publication.
    if (!m_exit.hostWaitingSince)
        m_network.Playing()->CloseScreens();
    const bool published = Publish();
    const auto exit = DecideHostExit(m_exit, aFrame, published);
    if (!exit.notice.empty())
        m_port.Notify(exit.notice);
    if (!exit.disconnect)
    {
        if (!m_exit.hostWaitingSince)
            m_exit.hostWaitingSince = aFrame.now;
        return;
    }
    if (!published)
        m_problem = exit.notice;
    Disconnect();
}

void PlaySession::Disconnect()
{
    m_port.BindInput(nullptr);
    if (m_visit)
        m_visit->Close();
    else
        m_network.Close();
}

void PlaySession::BetweenFrames(bool aCreating)
{
    const auto frame = m_port.Pump(m_network.Playing());
    if (!frame.ready || frame.changingWorld || frame.transferring || frame.mainMenu)
        if (const auto input = m_network.Callbacks())
            input->playing = false;
    if (m_network.Hosting() && !HostFrame(frame))
        return;
    const bool exiting = Leaving() && (m_network.Connecting() || m_network.Playing());
    if (LeftForMenu(frame, m_network.InParty()))
    {
        if (m_stage == Stage::Guest)
            m_exit.cause = GuestDeparture::MainMenu;
        Disconnect();
    }
    else if (exiting)
        LeaveParty(frame);
    else
        Service(frame.now);

    if (m_network.Held())
        return;
    // A refreshed catalogue can arrive after the pick. Only a visitor still in
    // the original game may save while choosing again.
    if (m_stage == Stage::Guest && m_network.Offer() && !aCreating && !m_exit.changedRoom && !frame.displaced)
    {
        m_stage = Stage::Choosing;
        m_port.BeginSaves(SaveMode::Solo, {});
    }
    auto* game = m_network.Playing();
    auto input = game ? m_network.Callbacks() : nullptr;
    if (game && input)
    {
        input->PublishLife(*game);
        input->playing = m_network.InParty() && !Leaving() && frame.ready && !frame.changingWorld &&
                         !frame.transferring && !frame.mainMenu && game->AcceptingInput();
    }
    m_port.BindInput(std::move(input));
    if (game && frame.ready)
    {
        if (m_reading && !frame.readingItems)
            game->Items().ReadersFinished();
        m_reading = frame.readingItems;
    }
    if (m_visit)
        m_visit->BetweenFrames();
    else
        m_network.BetweenFrames();
    if (!exiting)
    {
        static_cast<void>(Capture(frame, ProgressBoundary::Playing));
        Publish();
    }
    m_port.DrainSaves();
    if (m_stage != Stage::Idle && !m_network.Playing() && !m_network.Connecting())
    {
        if (!Leaving())
            m_exit.cause = GuestDeparture::LostHost;
        if (m_network.Closed())
            Depart(frame, aCreating);
    }
}

void PlaySession::Depart(const PlayFrame& aFrame, bool aCreating)
{
    switch (DecideDeparture(m_exit, aFrame, m_stage == Stage::Guest, aCreating))
    {
    case DepartureStep::Wait:
        return;
    case DepartureStep::Finish:
        return Finish();
    case DepartureStep::RestoreBackup: {
        const auto result = m_port.RestoreBackup();
        if (result == LoadResult::Loaded)
            return Finish();
        if (result == LoadResult::Pending || result == LoadResult::Reverting)
            return;
        m_port.ClearFade();
        m_problem = BackupFailureNotice();
        m_port.Notify(m_problem);
        return;
    }
    case DepartureStep::RequestMenu:
        ++m_exit.fades;
        m_exit.lastFade = aFrame.now;
        m_port.RequestMainMenu();
        return;
    case DepartureStep::Stalled:
        if (!std::exchange(m_exit.stalled, true))
            m_port.Notify(DescribeJoin({.leaving = true, .stalled = true}).message);
        return;
    }
}

void PlaySession::Finish()
{
    // Steam can close the host during Service, before a final capture. Only the host pins a publication.
    if (const auto last = std::exchange(m_lastHost, {}); last && !m_port.Archive().KeepTimers(*last))
        m_port.Notify(HostRecordNotice());
    m_port.EndVisit();
    m_progress = {};
    m_port.BeginSaves(SaveMode::Solo, {});
    m_exit = {};
    m_reading = false;
    m_stage = Stage::Idle;
}
} // namespace Coop
