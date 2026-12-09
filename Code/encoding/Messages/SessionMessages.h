#pragma once

#include <Wire/Message.h>
#include <Values/ActorWhereabouts.h>
#include <Values/BodyFrame.h>
#include <Values/GameId.h>
#include <Values/GraphOps.h>
#include <Values/Inventory.h>
#include <Values/Perks.h>
#include <Values/Recipe.h>
#include <Values/RecordPart.h>
#include <Values/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

enum ChatMessageType : unsigned char
{
    kSystemMessage = 0,
    kPlayerChat
};

namespace Payloads
{
// A player's name in the party's lists, when its character is renamed or the host loads another (PlayerId: the
// notification's).
struct PlayerName
{
    bool operator==(const PlayerName&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, Name); }

    uint32_t PlayerId{};
    std::string Name;
};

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

struct SendChatMessage
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(ChatMessage); }
    bool operator==(const SendChatMessage&) const noexcept = default;

    std::string ChatMessage;
};

struct PlayerJoined
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(PlayerId, Username, Level, IsHost, Arrived);
    }
    bool operator==(const PlayerJoined&) const noexcept = default;

    uint32_t PlayerId{};
    std::string Username;
    uint16_t Level{};
    // The session's host (the authority, who alone may kick).
    bool IsHost{};
    // Joining now, not one already in the session (each is announced to a newcomer).
    bool Arrived{};
};

struct PlayerLeft
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, Username); }
    bool operator==(const PlayerLeft&) const noexcept = default;

    uint32_t PlayerId{};
    std::string Username;
};

struct PlayerLevel
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(PlayerId, NewLevel); }
    bool operator==(const PlayerLevel&) const noexcept = default;

    uint32_t PlayerId{};
    uint16_t NewLevel{};
};

struct PlayerLevelRequest
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(NewLevel); }
    bool operator==(const PlayerLevelRequest&) const noexcept = default;

    uint16_t NewLevel{};
};

struct SettingsChange
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Difficulty); }
    bool operator==(const SettingsChange&) const noexcept = default;

    uint32_t Difficulty{};
};
} // namespace Payloads

struct NotifyPlayerName final : MessageOf<Payloads::PlayerName, kNotifyPlayerName> {};
struct NotifyChatMessageBroadcast final : MessageOf<Payloads::ChatMessageBroadcast, kNotifyChatMessageBroadcast> {};
struct SendChatMessageRequest final : MessageOf<Payloads::SendChatMessage, kSendChatMessageRequest> {};
struct NotifyPlayerJoined final : MessageOf<Payloads::PlayerJoined, kNotifyPlayerJoined> {};
struct NotifyPlayerLeft final : MessageOf<Payloads::PlayerLeft, kNotifyPlayerLeft> {};
struct NotifyPlayerLevel final : MessageOf<Payloads::PlayerLevel, kNotifyPlayerLevel> {};
struct PlayerLevelRequest final : MessageOf<Payloads::PlayerLevelRequest, kPlayerLevelRequest> {};
struct NotifySettingsChange final : MessageOf<Payloads::SettingsChange, kNotifySettingsChange> {};
