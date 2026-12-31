#include "Fixtures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace
{
using Json = nlohmann::json;

bool String(const Json& acObject, const char* acKey, Rml::String& aValue)
{
    if (!acObject.contains(acKey))
        return true;
    if (!acObject[acKey].is_string())
        return false;
    aValue = acObject[acKey].get<std::string>();
    return true;
}

bool Boolean(const Json& acObject, const char* acKey, bool& aValue)
{
    if (!acObject.contains(acKey))
        return true;
    if (!acObject[acKey].is_boolean())
        return false;
    aValue = acObject[acKey].get<bool>();
    return true;
}

template <class T> bool Number(const Json& acObject, const char* acKey, T& aValue, float aMinimum, float aMaximum)
{
    if (!acObject.contains(acKey))
        return true;
    if (!acObject[acKey].is_number())
        return false;
    const double value = acObject[acKey].get<double>();
    if (!std::isfinite(value) || value < aMinimum || value > aMaximum ||
        (std::is_integral_v<T> && std::floor(value) != value))
        return false;
    aValue = static_cast<T>(value);
    return true;
}

// Every entry of an optional list.
template <class F> bool Each(const Json& acObject, const char* acKey, const F& acRead)
{
    return !acObject.contains(acKey) || (acObject[acKey].is_array() && std::ranges::all_of(acObject[acKey], acRead));
}

bool ReadParty(const Json& acData, Ui::PartyModel& aParty)
{
    return Boolean(acData, "party_visible", aParty.Visible) && Number(acData, "party_opacity", aParty.Opacity, 0, 1) &&
           Each(acData, "party", [&](const Json& entry) {
               auto& member = aParty.Members.emplace_back();
               return entry.is_object() && String(entry, "name", member.Name) &&
                      Boolean(entry, "host", member.IsHost) && Number(entry, "level", member.Level, 0, 1000) &&
                      Number(entry, "health", member.Health, -1, 1);
           });
}

bool ReadChat(const Json& acChat, Ui::ChatModel& aChat)
{
    return acChat.is_object() && Boolean(acChat, "open", aChat.Open) && String(acChat, "draft", aChat.Draft) &&
           Each(acChat, "lines", [&](const Json& entry) {
               auto& line = aChat.Lines.emplace_back();
               return entry.is_object() && String(entry, "name", line.Name) && String(entry, "text", line.Text) &&
                      Boolean(entry, "system", line.System) && Boolean(entry, "perished", line.Perished);
           });
}

bool ReadJoin(const Json& acJoin, Ui::JoinModel& aJoin)
{
    if (!acJoin.is_object() || !Boolean(acJoin, "visible", aJoin.Visible) || !String(acJoin, "state", aJoin.State) ||
        !Number(acJoin, "step", aJoin.Step, 0, 6) || !Number(acJoin, "completed", aJoin.Completed, 0, 6) ||
        !Number(acJoin, "progress", aJoin.Progress, -1, 1) || !String(acJoin, "address", aJoin.Address) ||
        !String(acJoin, "reason", aJoin.Reason) || !String(acJoin, "message", aJoin.Message) ||
        !Number(acJoin, "selected", aJoin.Selected, 0, 64))
        return false;
    constexpr std::array states{
        "idle",   "connecting", "checking", "receiving_world", "creating_character", "loading",
        "joined", "hosting",    "refused",  "ended",           "reconnecting",       "choosing_character"};
    if (std::ranges::find(states, aJoin.State) == states.end())
        return false;
    const bool lists = Each(acJoin, "details",
                            [&](const Json& detail) {
                                if (detail.is_string())
                                    aJoin.Details.push_back(detail.get<std::string>());
                                return detail.is_string();
                            }) &&
                       Each(acJoin, "characters", [&](const Json& row) {
                           auto& character = aJoin.Characters.emplace_back();
                           return row.is_object() && String(row, "number", character.Number) &&
                                  String(row, "name", character.Name) && String(row, "source", character.Source);
                       });
    const bool failed = aJoin.State == "refused" || aJoin.State == "ended";
    return lists && (aJoin.State != "choosing_character" || !aJoin.Characters.empty()) &&
           (!failed || (!aJoin.Reason.empty() && !aJoin.Message.empty()));
}

bool ReadDeath(const Json& acDeath, Ui::DeathModel& aDeath)
{
    return acDeath.is_object() && Boolean(acDeath, "visible", aDeath.Visible) && String(acDeath, "name", aDeath.Name) &&
           String(acDeath, "status", aDeath.Status) && Number(acDeath, "leash_seconds", aDeath.LeashSeconds, 0, 60);
}

bool Parse(const Json& acData, Ui::PartyModel& aParty, Ui::ChatModel& aChat, Ui::JoinModel& aJoin, Ui::DeathModel& aDeath)
{
    return acData.is_object() && ReadParty(acData, aParty) &&
           (!acData.contains("chat") || ReadChat(acData["chat"], aChat)) &&
           (!acData.contains("join") || ReadJoin(acData["join"], aJoin)) &&
           (!acData.contains("death") || ReadDeath(acData["death"], aDeath));
}
} // namespace

bool LoadFixture(const std::filesystem::path& acPath, Ui::PartyModel& aParty, Ui::ChatModel& aChat,
                 Ui::JoinModel& aJoin, Ui::DeathModel& aDeath, Ui::PlayerColors& aColors)
{
    std::ifstream stream(acPath);
    Ui::PartyModel party;
    Ui::ChatModel chat;
    Ui::JoinModel join;
    Ui::DeathModel death;
    const auto data = Json::parse(stream, nullptr, false);
    if (!stream || !Parse(data, party, chat, join, death))
    {
        std::fprintf(stderr, "Invalid UI fixture: %s\n", acPath.string().c_str());
        return false;
    }
    aParty.Members = std::move(party.Members);
    aParty.Visible = party.Visible;
    aParty.Opacity = party.Opacity;
    for (auto& member : aParty.Members)
        member.Color = aColors.ForName(member.Name);
    aChat.Lines = std::move(chat.Lines);
    for (auto& line : aChat.Lines)
        if (!line.System)
            line.Color = aColors.ForName(line.Name);
    aChat.Open = chat.Open;
    aChat.Draft = std::move(chat.Draft);
    const auto handle = aJoin.Handle;
    aJoin = std::move(join);
    aJoin.Handle = handle;
    aParty.Handle.DirtyAllVariables();
    aChat.Handle.DirtyAllVariables();
    aJoin.Handle.DirtyAllVariables();
    const auto deathHandle = aDeath.Handle;
    aDeath = std::move(death);
    aDeath.Handle = deathHandle;
    aDeath.Handle.DirtyAllVariables();
    return true;
}
