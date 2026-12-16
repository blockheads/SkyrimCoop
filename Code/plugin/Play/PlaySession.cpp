#include <Play/PlaySession.h>
#include <Play/Runtime.h>
#include <Play/SaveGate.h>
#include <Play/Storage.h>
#include <Utils.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Exit.h>
#include <chrono>
#include <spdlog/spdlog.h>
#include <utility>

namespace Coop::Runtime
{
void PlaySession::BetweenFrames(bool aCreating)
{
    m_play.BetweenFrames(aCreating);
    if (m_network.InParty() && !m_network.Held() && !Saves().ChangingWorld() && !Saves().Transferring() && Ready())
        m_difficulty.Update(m_network.Playing(), m_network.Hosting());
}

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
    if (host.player && !Saves().PrepareHostIdentity())
        return {.problem = "Skyrim could not select the current character for saving."};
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

std::shared_ptr<const SaveAccess> PlaySession::PublishSaves(std::shared_ptr<const std::string> aRecords)
{
    return Runtime::PublishSaves(std::move(aRecords));
}

void PlaySession::DrainSaves()
{
    auto* game = m_network.Playing();
    Runtime::DrainSaves(game ? &game->Tools() : nullptr);
}

std::optional<Character> PlaySession::TakeGuest()
{
    return Saves().TakeGuest();
}

LoadResult PlaySession::RestoreBackup()
{
    return Saves().RestoreBackup();
}

void PlaySession::ClearRefusedLoad()
{
    Native::ClearRefusedLoad();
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
    m_difficulty.Stop();
    Saves().EndVisit();
}

void PlaySession::Notify(std::string_view aMessage)
{
    Utils::ShowHudMessage(std::string(aMessage));
}
} // namespace Coop::Runtime
