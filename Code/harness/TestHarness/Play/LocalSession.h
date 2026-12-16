#pragma once
#include <TestHarness/Play/Session.h>
#include <chrono>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string>

namespace TestHarness
{
// session.txt and join_world drive one local visit. The request identifies its heartbeats through creation and loading.
struct LocalSession
{
    using Clock = std::chrono::steady_clock;
    std::string request;
    std::string state{"idle"};
    std::string error;
    uint16_t port{};

    [[nodiscard]] nlohmann::json JoinWorld(const nlohmann::json& aRequest);
    void Disconnect();
    void Poll(const std::filesystem::path& aDirectory, Clock::time_point aNow);

  private:
    std::string m_lastFile;
    SessionRequest m_command;
    Clock::time_point m_deadline;
};
} // namespace TestHarness
