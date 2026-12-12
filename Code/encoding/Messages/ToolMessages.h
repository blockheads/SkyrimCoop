#pragma once

#include <Wire/Message.h>
#include <ChatMessageTypes.h>
#include <Values/Identity.h>

namespace Payloads
{
// A player's /bug (docs/design/bug-reports.md): the text to the host, which names the report and sends it to every
// game, each writing its own part.
struct BugReport
{
    bool operator==(const BugReport&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Text, Id, By, SessionTick); }

    std::string Text;
    std::string Id;          // the host's: every game's part goes under it
    std::string By;          // the player who typed it
    uint64_t SessionTick{};  // the host's clock when it got it
};

// Commands keep the sender's life for placement. Only the session supplies the sender's identity.
struct DevCommand
{
    std::string line;
    Coop::ActorLife body;
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::Blob(line, kChatMaxLength), body);
    }
    bool operator==(const DevCommand&) const = default;
};
} // namespace Payloads

struct BugReportRequest final : MessageOf<Payloads::BugReport, kBugReportRequest> {};
struct NotifyBugReport final : MessageOf<Payloads::BugReport, kNotifyBugReport> {};
struct DevCommandRequest final : MessageOf<Payloads::DevCommand, kDevCommandRequest> {};
struct NotifyDevCommand final : MessageOf<Payloads::DevCommand, kNotifyDevCommand> {};
