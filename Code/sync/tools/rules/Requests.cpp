#include <tools/rules/Chat.h>
#include <tools/rules/Requests.h>

namespace Coop
{
ReportStep DecidePartyReport(const PartyProfile* apSender, bool aEntering, std::string_view aText, uint64_t aNow,
                             uint64_t aNext)
{
    if (!apSender || aEntering || !ValidReport(aText))
        return ReportStep::Ignore;
    return aNow < aNext ? ReportStep::Wait : ReportStep::Publish;
}

bool KeepsReport(const ReportNotice& aReport)
{
    return aReport.number != ActionId{} && ValidReport(aReport.text) && ValidReport(aReport.by);
}

DeveloperStep DecideDeveloper(const PartyProfile* apSender, bool aEntering, ActorLife aBody, std::string_view aLine)
{
    if (!apSender || !apSender->alive || apSender->body != aBody || aEntering)
        return DeveloperStep::Ignore;
    const auto parsed = Dev::Parse(aLine);
    if (!parsed.run || ChatText(aLine) != aLine)
        return DeveloperStep::Ignore;
    return Dev::IsWorld(parsed.run->kind) ? DeveloperStep::Host : DeveloperStep::Everyone;
}

bool RunsHere(const Dev::Command& aCommand, bool aHost)
{
    return aHost || !Dev::IsWorld(aCommand.kind);
}

bool AnnouncesJoin(bool aDirect, bool aEntering)
{
    return aDirect || aEntering;
}

bool OnlyChats(bool aSession, const PartyProfile* apLocal)
{
    return aSession || (apLocal && !apLocal->alive);
}

ChatCommand ForCharacter(ChatCommand aCommand, const PartyProfile* apLocal)
{
    if (aCommand.action == ChatAction::Developer && !apLocal)
        return {ChatAction::Notify, "Wait for your character to enter the world."};
    return aCommand;
}
} // namespace Coop
