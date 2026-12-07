#pragma once

#include <Wire/Message.h>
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

// A dev chat command (docs/design/dev-commands.md): the line as typed; the host's names who typed it.
struct DevCommand
{
    bool operator==(const DevCommand&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Line, By); }

    std::string Line;
    std::string By;
};
} // namespace Payloads

struct BugReportRequest final : MessageOf<Payloads::BugReport, kBugReportRequest> {};
struct NotifyBugReport final : MessageOf<Payloads::BugReport, kNotifyBugReport> {};
struct DevCommandRequest final : MessageOf<Payloads::DevCommand, kDevCommandRequest> {};
struct NotifyDevCommand final : MessageOf<Payloads::DevCommand, kNotifyDevCommand> {};
