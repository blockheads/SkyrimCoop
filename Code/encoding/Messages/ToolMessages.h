#pragma once

#include <Wire/Message.h>
#include <ChatMessageTypes.h>
#include <Values/PartyTools.h>

namespace Payloads
{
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

struct BugReportRequest final : MessageOf<Coop::ChatSubmission, kBugReportRequest> {};
struct NotifyBugReport final : MessageOf<Coop::ReportNotice, kNotifyBugReport> {};
struct DevCommandRequest final : MessageOf<Payloads::DevCommand, kDevCommandRequest> {};
struct NotifyDevCommand final : MessageOf<Payloads::DevCommand, kNotifyDevCommand> {};
