#include <Play/PlaySession.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <Utils.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Exit.h>
#include <adapters/Saves/Progress.h>
#include <chrono>
#include <spdlog/spdlog.h>

namespace Coop::Runtime
{
namespace
{
uint64_t Now()
{
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}
} // namespace

uint16_t PlaySession::Host(uint64_t aAccount)
{
    if (!Idle() || !Ready() || !Saves().Idle())
        return 0;
    m_problem.clear();
    if (Saves().InvalidRecords())
    {
        m_problem = "The save's party record could not be read.";
        return 0;
    }
    const auto saved = Saves().Archive().Open();
    const auto* records = saved ? &*saved : nullptr;
    auto player = m_profiles.HostPlayer(aAccount, records);
    if (!player)
    {
        m_problem = m_profiles.Problem();
        return 0;
    }
    const auto world = m_profiles.NewWorldId();
    const auto port = m_visit ? m_visit->Host(world, *player, records) : m_network.Host(world, *player, records);
    if (!port)
        return 0;
    m_account = aAccount;
    m_progress.Start(std::move(*player));
    m_mode = SaveMode::Host;
    BeginSaves(m_mode, static_cast<uint64_t>(world));
    Publish();
    Attach(m_network.Callbacks());
    return port;
}

void PlaySession::Joining(uint64_t aAccount)
{
    m_problem.clear();
    m_account = aAccount;
    m_mode = SaveMode::Guest;
    BeginSaves(m_mode, 0);
}

void PlaySession::Publish()
{
    auto* game = m_network.Playing();
    if (!game || !m_network.Hosting() || Saves().ChangingWorld())
        return;
    PublishSaves(Saves().Archive().Publish(*game));
}

void PlaySession::Service()
{
    if (m_network.Hosting() && Saves().ChangingWorld())
        return;
    if (m_network.Hosting())
        BeginSaves(m_mode, static_cast<uint64_t>(m_network.Playing()->World()));
    const auto now = Now();
    if (m_visit)
    {
        auto events = m_visit->Update(now);
        m_invites.append_range(events.joinRequests);
    }
    else
        m_network.Update(now);
    Publish();
}

void PlaySession::Update()
{
    m_serviced = true;
    Service();
}

bool PlaySession::RestoreHost(LoadResult aLoad)
{
    if (!m_network.Hosting() || aLoad == LoadResult::Playing)
        return true;
    if (aLoad == LoadResult::Refused)
    {
        Utils::ShowHudMessage("Skyrim refused the load. The party is still in the previous world.");
        return true;
    }
    if (aLoad == LoadResult::Pending)
        return false;

    // No actor or player record from the old world can be applied after PrepareForLoad.
    BeginSaves(SaveMode::Host, 0);
    m_progress.Stop();
    Attach(nullptr);
    static_cast<void>(m_network.HoldHost());
    if (aLoad == LoadResult::Reverting)
        return false;
    if (aLoad == LoadResult::Loaded)
    {
        const auto saved = Saves().Archive().Open();
        const auto* records = saved ? &*saved : nullptr;
        auto player = m_profiles.HostPlayer(m_account, records);
        if (player)
        {
            const auto world = m_profiles.NewWorldId();
            if (m_network.ResumeHost(world, *player, records))
            {
                BeginSaves(SaveMode::Host, static_cast<uint64_t>(world));
                m_progress.Start(std::move(*player));
                spdlog::info("Restored party after native load");
                return true;
            }
        }
    }
    m_problem = "The host loaded a different world, but the party could not enter it. The session ended.";
    spdlog::warn("{}", m_problem);
    StopNetwork();
    return true;
}

void PlaySession::Capture()
{
    if (!m_network.InParty() || !Ready())
        return;
    if (!m_network.Hosting())
    {
        if (auto player = Saves().TakeGuest())
        {
            BeginSaves(m_mode, static_cast<uint64_t>(m_network.Playing()->World()));
            m_progress.Start(std::move(*player));
            Saves().ForgetBackup();
        }
    }
    static_cast<void>(m_progress.Capture(*m_network.Playing(), m_profiles, m_network.Hosting()));
}

void PlaySession::BetweenFrames(bool aCreating)
{
    const bool serviced = std::exchange(m_serviced, false);
    const auto load = Saves().Pump(m_network.Playing());
    if (!RestoreHost(load))
        return;
    // The main menu has no regular VM job. Never pump the same frame twice.
    if (!serviced)
        Service();

    auto* game = m_network.Playing();
    if (m_network.InParty() && Native::MainMenuOpen() && !Saves().Transferring())
    {
        StopNetwork();
        game = nullptr;
    }
    Attach(game ? m_network.Callbacks() : nullptr);
    if (game && m_network.Hosting())
        BeginSaves(m_mode, static_cast<uint64_t>(game->World()));
    if (game && Ready())
    {
        static_cast<void>(Native::WatchProgress());
        const bool reading = Native::ReadingItems();
        if (m_reading && !reading)
            game->Items().ReadersFinished();
        m_reading = reading;
    }
    // A guest can receive a save at the main menu. A closing session can still own native objects.
    if (m_visit)
        m_visit->BetweenFrames();
    else
        m_network.BetweenFrames();
    Capture();
    Publish();
    DrainSaves();
    if (!aCreating && m_mode != SaveMode::Solo && m_network.Closed())
        Depart();
}

void PlaySession::StopNetwork()
{
    Attach(nullptr);
    if (m_visit)
        m_visit->Close();
    else
        m_network.Close();
}

void PlaySession::Leave(GuestDeparture aCause)
{
    if (Leaving() || Idle())
        return;
    if (m_network.InParty() && Ready() && !Saves().ChangingWorld())
    {
        static_cast<void>(
            m_progress.Capture(*m_network.Playing(), m_profiles, m_network.Hosting(), ProgressBoundary::Exit));
        Service();
    }
    m_departure = aCause;
    StopNetwork();
}

void PlaySession::Finish()
{
    Saves().EndVisit();
    m_mode = SaveMode::Solo;
    m_progress.Stop();
    m_departure = GuestDeparture::None;
    m_changedRoom = false;
    m_reading = false;
    m_fades = 0;
    m_stalled = false;
    BeginSaves(SaveMode::Solo, 0);
}

void PlaySession::Depart()
{
    if (Saves().Transferring())
        return;
    if (m_mode == SaveMode::Host || (!Saves().Displaced() && !m_changedRoom))
        return Finish();
    if (m_departure == GuestDeparture::None)
        m_departure = GuestDeparture::LostHost;
    if (Saves().HasBackup())
    {
        const auto result = Saves().RestoreBackup();
        if (result == LoadResult::Loaded)
            return Finish();
        if (result == LoadResult::Pending || result == LoadResult::Reverting)
            return;
        Saves().ForgetBackup();
        Saves().ClearFade();
        m_problem = "Skyrim could not restore your previous game. Load your own save from the main menu.";
    }
    const auto now = Now();
    const auto exit =
        DecideGuestExit(m_departure, {Saves().ChangingWorld(), Native::MainMenuOpen(), m_fades, now - m_lastFade});
    switch (exit.step)
    {
    case ExitStep::ReturnToMenu:
        ++m_fades;
        m_lastFade = now;
        if (!Native::RequestMainMenu())
            spdlog::warn("Skyrim refused the requested return to the main menu");
        break;
    case ExitStep::Finished:
        Finish();
        break;
    case ExitStep::Stalled:
        if (!std::exchange(m_stalled, true))
            Utils::ShowHudMessage("Quit to Skyrim's main menu to finish leaving the session.");
        break;
    case ExitStep::Playing:
    case ExitStep::Wait:
        break;
    }
}
} // namespace Coop::Runtime
