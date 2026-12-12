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
    std::optional<Coop::CharacterSourceRow> source{Coop::CharacterSourceRow::Current};
    Coop::CharacterId character{};
    [[nodiscard]] bool Creating() const { return !source; }
    bool operator==(const SessionRequest&) const = default;
};

// A fresh id hosts. Guests append " join <port>" or " create <port>".
// Returning players can append " pick host <id>" or " pick local <id>" to a join.
// Requiring the decimal character id keeps two rows with the same name unambiguous.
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
    aLine.remove_prefix(creating ? create.size() : join.size());
    const auto suffix = aLine.find(' ');
    const auto port = ParsePort(aLine.substr(0, suffix));
    if (!port)
        return {};
    if (suffix == std::string_view::npos)
        return creating ? SessionRequest{*port, std::nullopt} : SessionRequest{*port};
    if (creating)
        return {};
    aLine.remove_prefix(suffix);
    constexpr std::string_view host = " pick host ", local = " pick local ";
    const bool onHost = aLine.starts_with(host);
    if (!onHost && !aLine.starts_with(local))
        return {};
    aLine.remove_prefix(onHost ? host.size() : local.size());
    uint64_t id{};
    const auto* end = std::to_address(aLine.end());
    const auto [last, ec] = std::from_chars(std::to_address(aLine.begin()), end, id);
    if (ec != std::errc{} || last != end || !id)
        return {};
    using Source = Coop::CharacterSourceRow;
    return SessionRequest{*port, onHost ? Source::Host : Source::Local, Coop::CharacterId{id}};
}

// Follow the same character across refreshed offers. Only the first New character click starts creation.
class SessionPicker
{
  public:
    explicit SessionPicker(const SessionRequest& aRequest = {})
        : m_source(aRequest.source), m_character(aRequest.character)
    {
    }

    [[nodiscard]] Coop::JoinDecision Next(const Coop::JoinPanel& aPanel)
    {
        const auto row = std::ranges::find_if(aPanel.choices, [this](const Coop::JoinRow& aRow) {
            if (!m_source)
                return !aRow.character;
            return aRow.character && aRow.character->source == *m_source &&
                   (m_character == Coop::CharacterId{} || aRow.character->shown.id == m_character);
        });
        if (row == aPanel.choices.end())
            return {};
        const auto index = static_cast<size_t>(row - aPanel.choices.begin());
        const auto input = Coop::DecideJoinAction(aPanel, aPanel.revision, index);
        if (input.action == Coop::JoinAction::Create)
            m_source = Coop::CharacterSourceRow::Created;
        else if (input.character)
            m_character = input.character->shown.id;
        return input;
    }

  private:
    std::optional<Coop::CharacterSourceRow> m_source; // The New character row has no source.
    Coop::CharacterId m_character{};
};
} // namespace TestHarness
