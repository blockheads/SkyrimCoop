#pragma once
#include <optional>
#include <string_view>
#include <tools/PartyTypes.h>
#include <tools/rules/Developer.h>

namespace Coop
{
enum class ReportStep : uint8_t
{
    Ignore,
    Wait,
    Publish
};
// A shared report can copy a whole save, so the party gets one at a time.
constexpr uint64_t kReportPauseMs = 5000;
[[nodiscard]] ReportStep DecidePartyReport(const PartyProfile* apSender, bool aEntering, std::string_view aText,
                                           uint64_t aNow, uint64_t aNext);
[[nodiscard]] bool KeepsReport(const ReportNotice& aReport);

enum class DeveloperStep : uint8_t
{
    Ignore,
    Host,
    Everyone
};
[[nodiscard]] DeveloperStep DecideDeveloper(const PartyProfile* apSender, bool aEntering, ActorLife aBody,
                                            std::string_view aLine);
[[nodiscard]] bool RunsHere(const Dev::Command& aCommand, bool aHost);

[[nodiscard]] bool AnnouncesJoin(bool aDirect, bool aEntering);
[[nodiscard]] bool OnlyChats(bool aSession, const PartyProfile* apLocal);
// A developer command acts on the sender's character, so it needs one.
[[nodiscard]] ChatCommand ForCharacter(ChatCommand aCommand, const PartyProfile* apLocal);
} // namespace Coop
