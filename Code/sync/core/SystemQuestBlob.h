#pragma once

#include <Structs/SystemQuestState.h>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

// A player's system quests as its record keeps them (PlayerRecord::Extras[SystemQuestState::kExtra]): a version, then
// the state's fields.
namespace SystemQuestBlob
{
inline constexpr uint32_t kVersion = 1;

[[nodiscard]] inline std::string Encode(const SystemQuestState& acState) noexcept
{
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Serialization::WriteVarInt(writer, kVersion);
    Wire::Write(writer, acState);
    return {reinterpret_cast<const char*>(buffer.GetData()), writer.Size()};
}

// None for a blob that is not one.
[[nodiscard]] inline std::optional<SystemQuestState> Decode(std::string_view aData) noexcept
{
    if (aData.empty())
        return std::nullopt;
    Wire::Buffer::Reader reader(std::span(reinterpret_cast<const uint8_t*>(aData.data()), aData.size()));
    if (Wire::Serialization::ReadVarInt(reader) != kVersion)
        return std::nullopt;
    SystemQuestState state;
    Wire::Read(reader, state);
    if (reader.Failed())
        return std::nullopt;
    return state;
}

[[nodiscard]] inline const SystemQuestState::Quest* Find(const SystemQuestState& acState, const GameId& acId) noexcept
{
    const auto it = std::ranges::find(acState.Quests, acId, &SystemQuestState::Quest::Id);
    return it == acState.Quests.end() ? nullptr : &*it;
}
} // namespace SystemQuestBlob
