#include <TestHarness/Play/LocalPlay.h>
#include <TestHarness/Play/LocalSession.h>
#include <fstream>
#include <nlohmann/json.hpp>

namespace TestHarness
{
namespace Play = Coop::LocalPlay;
constexpr auto kTimeout = std::chrono::seconds(190);

nlohmann::json LocalSession::JoinWorld(const nlohmann::json& aRequest)
{
    const auto it = aRequest.find("port");
    const auto number = it != aRequest.end() && it->is_number_integer() ? it->get<uint64_t>() : 0;
    if (!number || number > UINT16_MAX)
        return {{"ok", false}, {"error", "expected a host port from 1 to 65535"}};
    if (aRequest.contains("choose") && !aRequest["choose"].is_boolean())
        return {{"ok", false}, {"error", "expected a boolean choose"}};
    const auto mode = aRequest.value("choose", false) ? Play::PickMode::Interactive : Play::PickMode::Automatic;
    const auto host = static_cast<uint16_t>(number);
    if (state == "waiting_for_world" || !Play::Connect({host}, mode))
        return {{"ok", false}, {"error", "could not start the join from this game or menu"}};

    const auto now = Clock::now();
    request = "join_world " + std::to_string(now.time_since_epoch().count());
    state = "joining";
    port = host;
    error.clear();
    m_deadline = now + kTimeout;
    return {{"ok", true}, {"request", request}};
}

void LocalSession::Disconnect()
{
    Play::Disconnect();
    state = "disconnected";
}

void LocalSession::Poll(const std::filesystem::path& aDirectory, Clock::time_point aNow)
{
    // A file from the previous visit may still be on disk when a socket request arrives.
    std::ifstream file(aDirectory / "session.txt");
    std::string line;
    if (std::getline(file, line) && !line.empty() && line != m_lastFile)
    {
        if (const auto parsed = ParseSession(line))
        {
            m_lastFile = line;
            request = line;
            state = "waiting_for_world";
            port = parsed->port;
            m_command = *parsed;
            error.clear();
            m_deadline = aNow + kTimeout;
        }
    }
    if (state == "waiting_for_world" && Play::CanStart(m_command.Creating()))
    {
        if (port)
            state = Play::Connect(m_command) ? "joining" : "failed";
        else
        {
            port = Play::Host();
            state = port ? "ready" : "failed";
        }
        if (state == "failed")
            error = "could not open the local session";
    }
    // Skyrim owns the race menu. Start a fresh transfer deadline when the picker sends the choice.
    if ((state == "joining" || state == "creating") && Play::Creating() && Play::Connecting())
    {
        state = "creating";
        return;
    }
    if (state == "creating")
    {
        state = "joining";
        m_deadline = aNow + kTimeout;
    }
    if (state == "joining" && Play::ReadDeath().stage == Coop::RecoveryStage::Waiting)
    {
        // No save is in flight. Start the transfer deadline when the host chooses one.
        m_deadline = aNow + kTimeout;
        return;
    }
    if (state == "joining" && Play::Installed() && Play::InventoryStatus())
        state = "ready";
    if (state == "joining" && !Play::InSession())
    {
        state = "failed";
        error = "join cancelled or refused";
    }
    if ((state == "joining" || state == "waiting_for_world") && aNow >= m_deadline)
    {
        if (state == "joining")
            Play::Disconnect();
        state = "failed";
        error = "timed out waiting for both games";
    }
    if (state == "failed" && !Play::Problem().empty())
        error = Play::Problem();
    if (state == "ready" && !Play::InSession())
        state = "disconnected";
}
} // namespace TestHarness
