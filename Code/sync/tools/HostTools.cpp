#include <Messages/PartyToolsMessages.h>
#include <Messages/ToolMessages.h>
#include <core/Lookup.h>
#include <tools/HostTools.h>
#include <tools/rules/Chat.h>
#include <tools/rules/Developer.h>
#include <tools/rules/Difficulty.h>
#include <tools/rules/Requests.h>
#include <tools/rules/Roster.h>
#include <utility>

namespace Coop
{
void HostTools::Refuse(GameLoop, PlayerId aPlayer, std::string_view aReason)
{
    m_out.SendTo(aPlayer, MessageFrom<NotifyChatLine>({{}, ChatText(aReason)}));
}

void HostTools::Spent(GameLoop, PlayerId aPlayer, int64_t aGold)
{
    if (const auto* member = Find(m_members, aPlayer))
    {
        const auto text = ChatText(member->name + " spent " + std::to_string(aGold) + " gold");
        m_out.Broadcast(MessageFrom<NotifyChatLine>({{}, text}));
    }
}

void HostTools::PartyItem(GameLoop, const StackKey& aItem, std::string_view aFormName, PlayerId aFinder)
{
    const auto* finder = Find(m_members, aFinder);
    if (aFinder != PlayerId{} && !finder)
        return;
    m_out.Broadcast(MessageFrom<NotifyChatLine>({{}, DescribePartyItem(aItem, aFormName, finder)}));
}

void HostTools::Command(GameLoop, PlayerId aPlayer, std::string_view aCommand)
{
    if (const auto* member = Find(m_members, aPlayer))
    {
        const auto text = ChatText(member->name + " used " + std::string(aCommand) + ".");
        m_out.Broadcast(MessageFrom<NotifyChatLine>({{}, text}));
    }
}

void HostTools::Enter(GameLoop, PlayerId aPlayer)
{
    // A host load uses the same installation handshake without a fresh Enter.
    m_entering.insert(aPlayer);
}

void HostTools::Wait(GameLoop, PlayerId aPlayer, ActorLife aBody, const std::optional<CharacterSheet>& aSheet)
{
    // A name for chat, with no actor, inventory or authority in the wiped world.
    auto& profile = m_members[aPlayer];
    profile = DescribeMember(aPlayer, aBody, true, aSheet ? &*aSheet : nullptr, nullptr);
    m_out.Announce(MessageFrom<NotifyPartyMember>({aPlayer, profile, true}), aPlayer);
    for (const auto& [player, member] : m_members)
        m_out.SendTo(aPlayer, MessageFrom<NotifyPartyMember>({player, member}));
}

void HostTools::Join(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive,
                     const std::optional<CharacterSheet>& aSheet, const ActorRecord* apActor, bool aDirect)
{
    const bool entering = m_entering.erase(aPlayer) != 0;
    auto& member = m_members[aPlayer];
    member = DescribeMember(aPlayer, aBody, aAlive, aSheet ? &*aSheet : nullptr, apActor);
    m_out.Announce(MessageFrom<NotifyPartyMember>({aPlayer, member, AnnouncesJoin(aDirect, entering)}), aPlayer);
    if (m_difficulty)
        m_out.SendTo(aPlayer, MessageFrom<NotifyDifficulty>({*m_difficulty}));
}

void HostTools::Snapshot(GameLoop, PlayerId aRecipient, PlayerId aMember, bool aAlive, const ActorRecord* apActor)
{
    auto* member = Find(m_members, aMember);
    if (!member)
        return;
    *member = SnapshotMember(*member, aAlive, apActor);
    m_out.SendTo(aRecipient, MessageFrom<NotifyPartyMember>({aMember, *member}));
}

void HostTools::Leave(GameLoop, PlayerId aPlayer)
{
    m_entering.erase(aPlayer);
    if (m_members.erase(aPlayer))
        m_out.Announce(MessageFrom<NotifyPartyMember>({aPlayer, {}}));
}

void HostTools::Update(PlayerId aPlayer, const PartyProfile& aProfile)
{
    auto& member = m_members.at(aPlayer);
    if (member == aProfile)
        return;
    member = aProfile;
    m_out.Announce(MessageFrom<NotifyPartyMember>({aPlayer, member}));
}

void HostTools::Life(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive)
{
    if (const auto* member = Find(m_members, aPlayer))
        Update(aPlayer, WithLife(*member, aBody, aAlive));
}

void HostTools::Sheet(GameLoop, PlayerId aPlayer, const CharacterSheet& aSheet, bool aAlive)
{
    if (const auto* member = Find(m_members, aPlayer))
        Update(aPlayer, WithSheet(WithLife(*member, member->body, aAlive), aPlayer, aSheet));
}

void HostTools::Observe(GameLoop, const ActorRecord& aActor)
{
    // Every game already receives NotifyActorRecord. Only the next arrival needs this copy.
    if (auto* member = Find(m_members, aActor.owner))
        if (auto next = ObserveMember(member, aActor))
            *member = std::move(*next);
}

void HostTools::RestoreDifficulty(GameLoop, std::optional<uint32_t> aDifficulty)
{
    m_difficulty = aDifficulty;
}

bool HostTools::OnRequest(GameLoop aLoop, PlayerId aSender, const RequestMessage& aMessage, uint64_t aNow)
{
    if (const auto* report = MessageAs<BugReportRequest>(aMessage))
    {
        const auto* member = Find(m_members, aSender);
        switch (DecidePartyReport(member, m_entering.contains(aSender), report->text, aNow, m_nextReport))
        {
        case ReportStep::Ignore:
            break;
        case ReportStep::Wait:
            Refuse(aLoop, aSender, "A party report just started. Try again in a moment.");
            break;
        case ReportStep::Publish:
            m_nextReport = aNow + kReportPauseMs;
            m_out.Broadcast(MessageFrom<NotifyBugReport>({m_out.NewAction(), member->name, report->text, aNow}));
            break;
        }
        return true;
    }
    if (const auto* request = MessageAs<DevCommandRequest>(aMessage))
    {
        const auto* member = Find(m_members, aSender);
        const auto step = DecideDeveloper(member, m_entering.contains(aSender), request->body, request->line);
        if (step == DeveloperStep::Ignore)
            return true;
        Command(aLoop, aSender, request->line);
        const auto notice = MessageFrom<NotifyDevCommand>(*request);
        if (step == DeveloperStep::Host)
            m_out.SendTo(m_host, notice);
        else
            m_out.Broadcast(notice);
        return true;
    }
    if (const auto* line = MessageAs<RequestChatLine>(aMessage))
    {
        if (const auto speech = DecideSpeech(aSender, m_members.contains(aSender), line->text))
            m_out.Announce(MessageFrom<NotifyChatLine>(*speech));
        return true;
    }
    if (const auto* setting = MessageAs<RequestDifficulty>(aMessage))
    {
        switch (DecideDifficulty(m_host, aSender, setting->value, m_difficulty))
        {
        case DifficultyStep::Ignore:
            break;
        case DifficultyStep::Refuse:
            m_out.SendTo(aSender, MessageFrom<NotifyChatLine>({{}, std::string(kHostDifficultyOnly)}));
            break;
        case DifficultyStep::Publish:
            m_difficulty = setting->value;
            m_out.Broadcast(MessageFrom<NotifyDifficulty>(*setting));
            break;
        }
        return true;
    }
    return false;
}
} // namespace Coop
