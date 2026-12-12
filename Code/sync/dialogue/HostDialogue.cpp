#include <Messages/ConversationMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <algorithm>
#include <dialogue/HostDialogue.h>
#include <dialogue/rules/Lines.h>

namespace Coop
{
bool HostDialogue::Request(GameLoop, PlayerId aSender, const DialogueVote& aVote, const ActorFacts& aSpeaker)
{
    const bool valid = aSpeaker.alive && !aSpeaker.player && aSpeaker.body == aVote.speaker && aSpeaker.owner == m_host;
    if (aVote.action == DialogueAction::Force)
    {
        if (!InterruptOffers({aSender, aVote}, m_host, valid) ||
            (m_current.forced && m_current.speaker == aVote.speaker))
            return false;
        m_out.Broadcast(MessageFrom<NotifyConversation>({m_current, false, true, m_out.NewAction()}));
        m_pending.push_back({aSender, aVote});
        return true;
    }
    m_pending.push_back({aSender, aVote});
    return false;
}

void HostDialogue::Present(GameLoop, PlayerId aPlayer, bool aAlive)
{
    if (m_current.turn.conversation == ActionId{})
        return;
    if (aAlive && m_current.forced && !m_current.goodbye && !Participating(m_current, aPlayer))
    {
        m_current.participants.push_back(aPlayer);
        return Publish();
    }
    m_out.SendTo(aPlayer, MessageFrom<NotifyConversation>({m_current, false, false, m_out.NewAction()}));
}

void HostDialogue::Publish()
{
    if (m_sent == m_current)
        return;
    m_sent = m_current;
    m_out.Broadcast(MessageFrom<NotifyConversation>({m_current, false, false, m_out.NewAction()}), m_host);
}

void HostDialogue::Restore(PlayerId aPlayer)
{
    m_out.SendTo(aPlayer, MessageFrom<NotifyConversation>({m_current, true, false, m_out.NewAction()}));
}

void HostDialogue::Refuse(PlayerId aPlayer, std::string aReason)
{
    m_out.SendTo(aPlayer, MessageFrom<NotifyChatLine>({{}, std::move(aReason)}));
}

void HostDialogue::Finish(DialoguePort& aPort)
{
    aPort.End();
    m_current = {};
    m_rows.clear();
    m_skipped.reset();
    m_canSkip = false;
    m_build = 0;
}

void HostDialogue::Begin(DialoguePort& aPort, std::span<Talker> aParty, const DialogueRequest& aRequest)
{
    if (m_current.turn.conversation != ActionId{})
        Finish(aPort);
    const auto& [sender, vote] = aRequest;
    m_current.turn = {m_out.NewAction(), 1};
    m_current.speaker = vote.speaker;
    m_current.forced = vote.action == DialogueAction::Force;
    if (m_current.forced)
    {
        for (auto& member : aParty)
        {
            member.distance = aPort.Distance(vote.speaker, member.body);
            m_current.participants.push_back(member.player);
        }
        m_current.target = AnswerTo(aParty, m_current, m_host);
    }
    else
    {
        m_current.target = sender;
        m_current.participants.push_back(sender);
    }
    m_current.greeting = m_current.forced ? vote.greeting : 0;
    const auto cause = CauseOf(m_current, aParty, {.info = m_current.greeting});
    if (aPort.Start(cause, m_current.forced))
    {
        aPort.Face(cause);
        Refresh(aPort, aParty);
    }
    else
        Finish(aPort);
    if (m_current.turn.conversation == ActionId{})
        Refuse(sender, "They have nothing to say.");
}

void HostDialogue::Refresh(DialoguePort& aPort, std::span<Talker> aParty)
{
    const auto reading = aPort.Read(m_current.speaker);
    if (!reading.active)
        return Finish(aPort);
    std::erase_if(m_current.participants, [&](PlayerId aPlayer) {
        return std::ranges::find(aParty, aPlayer, &Talker::player) == aParty.end();
    });
    if (m_current.participants.empty())
        return Finish(aPort);
    if (!Participating(m_current, m_current.target))
    {
        for (auto& member : aParty)
            member.distance = aPort.Distance(m_current.speaker, member.body);
        m_current.target = AnswerTo(aParty, m_current, m_host);
        aPort.Face(CauseOf(m_current, aParty));
    }
    if (!m_current.greeting)
        m_current.greeting = reading.greeting;
    m_current.goodbye = reading.goodbye;
    m_current.turn.response = reading.response;
    m_canSkip = reading.canSkip && m_skipped != reading.response;
    auto rows = OfferLines(reading) ? MergeLines(aParty, reading.lines) : std::vector<JudgedRow>{};
    if (m_build == reading.build && m_rows == rows && m_current.choices == reading.choices)
        return;
    m_build = reading.build;
    ++m_current.turn.list;
    m_current.choices = reading.choices;
    m_current.highlight = KeepHighlight(m_current, rows);
    m_rows = std::move(rows);
    m_current.rows.clear();
    for (const auto& row : m_rows)
        m_current.rows.push_back(row.display);
    if (!m_rows.empty())
        m_current.picked.clear();
}

void HostDialogue::Observe(GameLoop, DialoguePort& aPort, std::span<Talker> aParty, const ActorFacts& aSpeaker)
{
    if (m_current.turn.conversation == ActionId{})
        return;
    if (aSpeaker.body != m_current.speaker || !aSpeaker.alive)
        Finish(aPort);
    else
        Refresh(aPort, aParty);
    Publish();
}

void HostDialogue::Reply(DialoguePort& aPort, std::span<Talker> aParty, PlayerId aPlayer, const DialogueLine& aLine)
{
    const auto previous = m_current.target;
    m_current.target = aPlayer;
    auto cause = CauseOf(m_current, aParty, aLine);
    ++cause.step;
    if (!aPort.Say(cause))
    {
        m_current.target = previous;
        Restore(aPlayer);
        return;
    }
    aPort.Face(cause);
    m_current.turn.step = cause.step;
    ++m_current.turn.list;
    m_rows.clear();
    m_current.rows.clear();
    m_current.highlight = 0;
    m_current.picked = aLine.text;
    m_out.Broadcast(MessageFrom<NotifyChatLine>({aPlayer, PickedChat(aLine.text)}));
    Refresh(aPort, aParty);
}

void HostDialogue::Act(GameLoop, DialoguePort& aPort, std::span<Talker> aParty, const DialogueRequest& aRequest,
                       const ActorFacts& aSpeaker)
{
    const auto& [sender, vote] = aRequest;
    const bool valid = aSpeaker.alive && !aSpeaker.player && aSpeaker.body == vote.speaker && aSpeaker.owner == m_host;
    // A native rebuild can precede the click by less than one network frame.
    if (vote.action == DialogueAction::Pick && m_current.turn.conversation != ActionId{})
        Refresh(aPort, aParty);
    const auto decision = DecideVote(m_current, m_rows, aRequest, aParty, m_host, valid, m_canSkip);
    switch (decision.result)
    {
    case VoteResult::Ignore:
        break;
    case VoteResult::Busy:
        Refuse(sender, "You can't start another conversation right now.");
        break;
    case VoteResult::Private:
        Refuse(sender, "Only the named player can say that.");
        Restore(sender);
        break;
    case VoteResult::Restore:
        Restore(sender);
        break;
    case VoteResult::Start:
        Begin(aPort, aParty, aRequest);
        break;
    case VoteResult::Join:
        m_current.participants.push_back(sender);
        break;
    case VoteResult::Leave:
        std::erase(m_current.participants, sender);
        Refresh(aPort, aParty);
        break;
    case VoteResult::Highlight:
        ++m_current.highlightChange;
        m_current.highlight = vote.row;
        break;
    case VoteResult::Pick:
        if (decision.line)
            Reply(aPort, aParty, sender, *decision.line);
        break;
    case VoteResult::Skip:
        m_skipped = m_current.turn.response;
        m_out.Broadcast(MessageFrom<NotifyNpcSpeech>({m_current.speaker, SpeechPart::Stop}), m_host);
        aPort.Skip();
        Refresh(aPort, aParty);
        break;
    }
    Publish();
}

void HostDialogue::Speech(GameLoop, NpcSpeech aSpeech, const ActorFacts& aSpeaker)
{
    if (aSpeaker.body != aSpeech.speaker || aSpeaker.player || aSpeaker.owner != m_host || !ValidSpeech(aSpeech))
        return;
    if (aSpeech.part == SpeechPart::Subtitle && aSpeech.speaker == m_current.speaker)
        aSpeech.force = true;
    m_out.Broadcast(MessageFrom<NotifyNpcSpeech>(aSpeech), m_host);
}
} // namespace Coop
