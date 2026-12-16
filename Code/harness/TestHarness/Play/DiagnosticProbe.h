#pragma once

#include <chrono>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace Coop
{
class NetworkGame;
}

namespace TestHarness
{
// Look up the visit afresh on the main thread. No game pointer survives the command.
using SessionLookup = Coop::NetworkGame* (*)();
void ObserveSession(SessionLookup aLookup);
void CountSent(bool aRequest, unsigned aOpcode, size_t aBytes);

// Scope the actual between-frame session pump, excluding command handling and status collection.
class DiagnosticFrame
{
  public:
    DiagnosticFrame();
    ~DiagnosticFrame();
    DiagnosticFrame(const DiagnosticFrame&) = delete;
    DiagnosticFrame& operator=(const DiagnosticFrame&) = delete;
    DiagnosticFrame(DiagnosticFrame&&) = delete;
    DiagnosticFrame& operator=(DiagnosticFrame&&) = delete;

  private:
    std::chrono::steady_clock::time_point m_start;
};

// The Steam observer lends its network for one request. Local status uses the registered session lookup.
[[nodiscard]] nlohmann::json ConnectionRows(const Coop::NetworkGame* apNetwork = nullptr);
[[nodiscard]] nlohmann::json LockOrderStatus();
[[nodiscard]] std::optional<nlohmann::json> DiagnosticProbe(std::string_view aCommand, const nlohmann::json& aRequest);
} // namespace TestHarness
