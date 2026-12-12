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
#include <utility>

namespace Coop::Runtime
{
PlayFrame PlaySession::Pump(Game* apGame)
{
    using namespace std::chrono;
    auto& saves = Saves();
    const auto load = saves.Pump(apGame);
    const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    const bool changing = saves.ChangingWorld();
    const bool transferring = saves.Transferring();
    const bool ready = !changing && !transferring && Ready();
    return {.now = static_cast<uint64_t>(now),
            .ordinary = load,
            .ready = ready,
            .mainMenu = Native::MainMenuOpen(),
            .readingItems = apGame && ready && Native::ReadingItems(),
            .idleStorage = saves.Idle(),
            .changingWorld = changing,
            .transferring = transferring,
            .invalidRecords = saves.InvalidRecords(),
            .displaced = saves.Displaced(),
            .backup = saves.HasBackup()};
}

PartyArchive& PlaySession::Archive()
{
    return Saves().Archive();
}

HostPlayer PlaySession::ReadHost(uint64_t aAccount, const WorldSave* apRecords)
{
    HostPlayer host;
    host.player = m_profiles.HostPlayer(aAccount, apRecords);
    if (host.player)
        host.world = m_profiles.NewWorldId();
    host.problem = m_profiles.Problem();
    return host;
}

void PlaySession::BindInput(std::shared_ptr<GameInput> aInput)
{
    Attach(std::move(aInput));
}

void PlaySession::BeginSaves(SaveMode aMode, WorldId aWorld)
{
    Runtime::BeginSaves(aMode, static_cast<uint64_t>(aWorld));
}

void PlaySession::PublishSaves(std::shared_ptr<const std::string> aRecords)
{
    Runtime::PublishSaves(std::move(aRecords));
}

void PlaySession::DrainSaves()
{
    Runtime::DrainSaves();
}

std::optional<Character> PlaySession::TakeGuest()
{
    return Saves().TakeGuest();
}

void PlaySession::Track(std::optional<Character> aCharacter)
{
    if (aCharacter)
        m_progress.Start(std::move(*aCharacter));
    else
        m_progress.Stop();
}

void PlaySession::Capture(Game& aGame, bool aHosting, ProgressBoundary aBoundary)
{
    static_cast<void>(Native::WatchProgress());
    static_cast<void>(m_progress.Capture(aGame, m_profiles, aHosting, aBoundary));
}

LoadResult PlaySession::RestoreBackup()
{
    return Saves().RestoreBackup();
}

void PlaySession::ForgetBackup()
{
    Saves().ForgetBackup();
}

void PlaySession::ClearFade()
{
    Saves().ClearFade();
}

void PlaySession::RequestMainMenu()
{
    if (!Native::RequestMainMenu())
        spdlog::warn("Skyrim refused the requested return to the main menu");
}

void PlaySession::EndVisit()
{
    Saves().EndVisit();
}

void PlaySession::Notify(std::string_view aMessage)
{
    Utils::ShowHudMessage(std::string(aMessage));
}
} // namespace Coop::Runtime
