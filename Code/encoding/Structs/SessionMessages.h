#pragma once

#include <Wire/Message.h>
#include <ChatMessageTypes.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
// A player's name in the party's lists, when its character is renamed or the host loads another (PlayerId: the
// notification's).
struct PlayerName
{
    bool operator==(const PlayerName&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, Name); }

    uint32_t PlayerId{};
    std::string Name{};
};
} // namespace Payloads

struct NotifyPlayerName final : MessageOf<Payloads::PlayerName, kNotifyPlayerName> {};

namespace Payloads
{
struct ChatMessageBroadcast
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(MessageType, PlayerName, ChatMessage);
    }
    bool operator==(const ChatMessageBroadcast&) const noexcept = default;

    ChatMessageType MessageType = kPlayerChat;
    std::string PlayerName;
    std::string ChatMessage;
};
} // namespace Payloads
struct NotifyChatMessageBroadcast final : MessageOf<Payloads::ChatMessageBroadcast, kNotifyChatMessageBroadcast> {};

namespace Payloads
{
struct SendChatMessage
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ChatMessage); }
    bool operator==(const SendChatMessage&) const noexcept = default;

    std::string ChatMessage;
};
} // namespace Payloads
struct SendChatMessageRequest final : MessageOf<Payloads::SendChatMessage, kSendChatMessageRequest> {};

namespace Payloads
{
struct PlayerJoined
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(PlayerId, Username, Level, IsHost, Arrived);
    }
    bool operator==(const PlayerJoined&) const noexcept = default;

    uint32_t PlayerId{};
    std::string Username{};
    uint16_t Level{};
    // The session's host (the authority, who alone may kick).
    bool IsHost{};
    // Joining now, not one already in the session (each is announced to a newcomer).
    bool Arrived{};
};
} // namespace Payloads
struct NotifyPlayerJoined final : MessageOf<Payloads::PlayerJoined, kNotifyPlayerJoined> {};

namespace Payloads
{
struct PlayerLeft
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, Username); }
    bool operator==(const PlayerLeft&) const noexcept = default;

    uint32_t PlayerId{};
    std::string Username;
};
} // namespace Payloads
struct NotifyPlayerLeft final : MessageOf<Payloads::PlayerLeft, kNotifyPlayerLeft> {};

namespace Payloads
{
struct PlayerLevel
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, NewLevel); }
    bool operator==(const PlayerLevel&) const noexcept = default;

    uint32_t PlayerId{};
    uint16_t NewLevel{};
};
} // namespace Payloads
struct NotifyPlayerLevel final : MessageOf<Payloads::PlayerLevel, kNotifyPlayerLevel> {};

namespace Payloads
{
struct PlayerLevelRequest
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NewLevel); }
    bool operator==(const PlayerLevelRequest&) const noexcept = default;

    uint16_t NewLevel{};
};
} // namespace Payloads
struct PlayerLevelRequest final : MessageOf<Payloads::PlayerLevelRequest, kPlayerLevelRequest> {};

namespace Payloads
{
struct SettingsChange
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Difficulty); }
    bool operator==(const SettingsChange&) const noexcept = default;

    uint32_t Difficulty{};
};
} // namespace Payloads
struct NotifySettingsChange final : MessageOf<Payloads::SettingsChange, kNotifySettingsChange> {};
