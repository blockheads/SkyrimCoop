#pragma once
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <join/rules/JoinPanel.h>
#include <memory>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] inline std::optional<uint16_t> ParsePort(std::string_view aPort)
{
    if (aPort.empty() || aPort.size() > 5)
        return {};
    uint16_t port{};
    const auto* end = std::to_address(aPort.end());
    const auto [last, ec] = std::from_chars(std::to_address(aPort.begin()), end, port);
    if (ec != std::errc{} || last != end || port == 0)
        return {};
    return port;
}

struct SessionRequest
{
    uint16_t port{}; // Zero hosts.
    bool create{};
    bool operator==(const SessionRequest&) const = default;
};

// A fresh id hosts. Guests append " join <port>" or " create <port>".
// Older scripts can still spell out " transfer" after the id.
[[nodiscard]] inline std::optional<SessionRequest> ParseSession(std::string_view aLine)
{
    constexpr size_t kIdSize = 32;
    if (aLine.size() < kIdSize ||
        aLine.substr(0, kIdSize).find_first_not_of("0123456789abcdef") != std::string_view::npos)
        return {};
    aLine.remove_prefix(kIdSize);
    constexpr std::string_view transfer = " transfer";
    if (aLine.starts_with(transfer))
        aLine.remove_prefix(transfer.size());
    if (aLine.empty())
        return SessionRequest{};

    constexpr std::string_view join = " join ", create = " create ";
    const bool creating = aLine.starts_with(create);
    if (!creating && !aLine.starts_with(join))
        return {};
    const auto port = ParsePort(aLine.substr(creating ? create.size() : join.size()));
    if (!port)
        return {};
    return SessionRequest{*port, creating};
}

// Follow the same character across refreshed offers. Only the first New character click starts creation.
class SessionPicker
{
  public:
    explicit SessionPicker(bool aCreate = false)
    {
        if (!aCreate)
            m_source = Coop::CharacterSourceRow::Current;
    }

    [[nodiscard]] Coop::JoinDecision Next(const Coop::JoinPanel& aPanel)
    {
        const auto row = std::ranges::find_if(aPanel.choices, [this](const Coop::JoinRow& aRow) {
            return m_source ? aRow.character && aRow.character->source == *m_source : !aRow.character;
        });
        if (row == aPanel.choices.end())
            return {};
        const auto index = static_cast<size_t>(row - aPanel.choices.begin());
        const auto input = Coop::DecideJoinAction(aPanel, aPanel.revision, index);
        if (input.action == Coop::JoinAction::Create)
            m_source = Coop::CharacterSourceRow::Created;
        return input;
    }

  private:
    std::optional<Coop::CharacterSourceRow> m_source; // The New character row has no source.
};
} // namespace TestHarness
