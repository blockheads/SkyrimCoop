#pragma once
#include <ChatMessageTypes.h>
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <optional>
#include <string>

namespace Coop
{
// The sender is the connection. A request has no slot for a name, player or system flag.
struct ChatSubmission
{
    std::string text;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Blob(text, kChatMaxLength));
    }
    bool operator==(const ChatSubmission&) const = default;
};

// Only the host assigns a report number and speaker. The receiving game chooses its own files.
struct ReportNotice
{
    ActionId number{};
    std::string by, text;
    uint64_t tick{};
    template <class T> void Fields(T& a) noexcept
    {
        a(number, Wire::Blob(by, kChatMaxLength), Wire::Blob(text, kChatMaxLength), tick);
    }
    bool operator==(const ReportNotice&) const = default;
};

struct PartySpeech
{
    PlayerId speaker{}; // Zero is reserved for a private notice from the host.
    std::string text;
    template <class T> void Fields(T& a) noexcept
    {
        a(speaker, Wire::Blob(text, kChatMaxLength));
    }
    bool operator==(const PartySpeech&) const = default;
};

struct PartyProfile
{
    ActorLife body;
    std::string name;
    uint16_t level{};
    float health{-1.f}; // Fraction of current maximum, or unavailable.
    bool alive{true};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, Wire::Blob(name, kChatMaxLength), level, health, alive);
    }
    bool operator==(const PartyProfile&) const = default;
};

struct MemberChange
{
    PlayerId player{};
    std::optional<PartyProfile> profile; // Absent when leaving.
    bool arrived{};                      // Only games already in the party see this.
    template <class T> void Fields(T& a) noexcept
    {
        a(player, profile, arrived);
    }
    bool operator==(const MemberChange&) const = default;
};

struct PartyDifficulty
{
    uint32_t value{};
    template <class T> void Fields(T& a) noexcept
    {
        a(value);
    }
    bool operator==(const PartyDifficulty&) const = default;
};
} // namespace Coop
