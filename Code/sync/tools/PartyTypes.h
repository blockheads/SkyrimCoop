#pragma once
#include <Values/PartyTools.h>
#include <map>
#include <optional>
#include <string>

namespace Coop
{
using PartyProfiles = std::map<PlayerId, PartyProfile>;

struct PartyRow
{
    PlayerId player{};
    std::string name;
    bool host{};
    int level{};
    float health{-1.f};
    bool operator==(const PartyRow&) const = default;
};

struct ChatLine
{
    PlayerId speaker{};
    std::string name, text;
    bool system{}, perished{};
    bool operator==(const ChatLine&) const = default;
};

enum class ChatAction : uint8_t
{
    Ignore,
    Say,
    Notify,
    Invite,
    Leave,
    Steam,
    ShowDifficulty,
    SetDifficulty,
    SetTime,
    SetWeather,
    Gather,
    Developer,
    Leash
};

struct ChatCommand
{
    ChatAction action{};
    std::string text; // Say, local notice, or the full Steam display name for Invite.
    uint32_t difficulty{};
    uint32_t minutes{};
    uint32_t weather{};
    std::optional<bool> leash;
};
} // namespace Coop
