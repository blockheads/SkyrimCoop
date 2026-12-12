#include <Messages/CopyMessages.h>
#include <Messages/DeathMessages.h>
#include <Messages/PairMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <Messages/TimeMessages.h>
#include <Messages/ToolMessages.h>
#include <core/Lookup.h>
#include <tools/PartyTools.h>
#include <tools/rules/Chat.h>
#include <tools/rules/Difficulty.h>
#include <tools/rules/Roster.h>
#include <utility>

namespace Coop
{
ChatCommand PartyTools::Submit(std::string_view aText)
{
    const auto* local = Find(m_members, m_session.Local());
    auto command = DecideCommand(aText, m_session.AcceptingInput(), m_session.Local() == m_host, m_difficulty,
                                 m_session.ChatOnly() || (local && !local->alive));
    if (command.action == ChatAction::Say)
        m_session.Send(MessageFrom<RequestChatLine>({command.text}));
    else if (command.action == ChatAction::Report)
        m_session.Send(MessageFrom<BugReportRequest>({command.text}));
    else if (command.action == ChatAction::Export)
        m_reports.push_back({m_session.World(), Name(m_session.Local()), m_session.Local() == m_host});
    else if (command.action == ChatAction::Developer)
    {
        if (local)
            m_session.Send(MessageFrom<DevCommandRequest>({command.text, local->body}));
        else
            Refuse("Wait for your character to enter the world.");
    }
    else if (command.action == ChatAction::Notify)
        Refuse(command.text);
    else if (command.action == ChatAction::SetDifficulty)
        ChooseDifficulty(command.difficulty);
    else if (command.action == ChatAction::SetTime || command.action == ChatAction::SetWeather)
        m_session.Send(MessageFrom<SetTimeCommandRequest>({command.minutes, command.weather}));
    else
        return command;
    return {};
}

void PartyTools::ChooseDifficulty(uint32_t aChoice)
{
    if (DecideDifficulty(m_host, m_session.Local(), aChoice, {}) == DifficultyStep::Publish)
        m_session.Send(MessageFrom<RequestDifficulty>({aChoice}));
}

void PartyTools::Add(ChatLine aLine)
{
    if (!aLine.text.empty())
        m_lines.push_back(std::move(aLine));
}

void PartyTools::Refuse(std::string_view aReason)
{
    Add(SystemLine(aReason));
}

std::string PartyTools::Name(PlayerId aPlayer) const
{
    const auto* profile = Find(m_members, aPlayer);
    return profile ? profile->name : PartyName({}, aPlayer);
}

std::vector<PartyRow> PartyTools::Roster() const
{
    return DescribeRoster(m_members, m_session.Local(), m_host);
}

std::vector<ChatLine> PartyTools::DrainChat()
{
    return std::exchange(m_lines, {});
}

void PartyTools::Change(const MemberChange& aChange, const PartyProfile* apKiller)
{
    const auto* previous = Find(m_members, aChange.player);
    if (!CanShowMember(previous, aChange))
        return;
    if (auto line = MemberNotice(previous, aChange, m_session.Local(), apKiller))
        Add(std::move(*line));
    if (aChange.profile)
        m_members[aChange.player] = *aChange.profile;
    else
        m_members.erase(aChange.player);
}

std::vector<ReportJob> PartyTools::DrainReports()
{
    return std::exchange(m_reports, {});
}

void PartyTools::OnNotice(GameLoop, const NotifyMessage& aMessage)
{
    if (const auto* report = MessageAs<NotifyBugReport>(aMessage))
    {
        if (report->number != ActionId{} && ValidReport(report->text) && ValidReport(report->by))
            m_reports.push_back({m_session.World(), Name(m_session.Local()), m_session.Local() == m_host, *report});
        return;
    }
    if (const auto* debug = MessageAs<NotifyDevCommand>(aMessage))
    {
        if (const auto command = Dev::Parse(debug->line).run;
            command && (!Dev::IsWorld(command->kind) || m_session.Local() == m_host))
            m_commands.push_back({*command, debug->body});
        return;
    }
    if (const auto* member = MessageAs<NotifyPartyMember>(aMessage))
        return Change(*member);
    if (const auto* speech = MessageAs<NotifyChatLine>(aMessage))
    {
        if (auto line = DescribeSpeech(*speech, Find(m_members, speech->speaker)))
            Add(std::move(*line));
    }
    if (const auto* setting = MessageAs<NotifyDifficulty>(aMessage); setting && !DifficultyName(setting->value).empty())
        m_difficulty = setting->value;
    if (const auto* actor = MessageAs<NotifyActorRecord>(aMessage); actor && actor->player)
    {
        if (auto profile = ObserveMember(Find(m_members, actor->owner), *actor))
            Change({actor->owner, std::move(profile)});
    }
    if (const auto* fall = MessageAs<NotifyPlayerFall>(aMessage))
    {
        const auto victim = PlayerOf(m_members, fall->body);
        if (const auto* member = Find(m_members, victim))
            Change({victim, WithLife(*member, fall->body, false)}, Find(m_members, PlayerOf(m_members, fall->killer)));
    }
    if (const auto* death = MessageAs<NotifyPairDeath>(aMessage))
    {
        // The live fatality precedes the durable dead actor. Match the actual players by life.
        const auto victim = PlayerOf(m_members, death->blow.victim);
        if (const auto* member = Find(m_members, victim))
            Change({victim, WithLife(*member, death->blow.victim, false)},
                   Find(m_members, PlayerOf(m_members, death->blow.attacker)));
    }
}
} // namespace Coop
