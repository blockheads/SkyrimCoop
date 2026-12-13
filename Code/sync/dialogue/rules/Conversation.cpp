#include <algorithm>
#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Lines.h>

namespace Coop
{
bool InterruptsMenus(const Conversation& aCurrent, const DialogueRequest& aRequest, PlayerId aHost, bool aValidSpeaker)
{
    const auto& [sender, vote] = aRequest;
    return sender == aHost && vote.action == DialogueAction::Force && aValidSpeaker &&
           (!vote.greeting || PluginLine(vote.greeting)) && !(aCurrent.forced && aCurrent.speaker == vote.speaker);
}

bool Participating(const Conversation& aCurrent, PlayerId aPlayer)
{
    return std::ranges::find(aCurrent.participants, aPlayer) != aCurrent.participants.end();
}

PlayerId AnswerTo(std::span<const Talker> aParty, const Conversation& aCurrent, PlayerId aHost)
{
    const Talker* best = nullptr;
    for (const auto& member : aParty)
    {
        if (!Participating(aCurrent, member.player))
            continue;
        if (member.player == aCurrent.target)
            return member.player;
        if (!best || (member.distance && (!best->distance || *member.distance < *best->distance)) ||
            (member.distance == best->distance && member.player == aHost))
            best = &member;
    }
    return best ? best->player : PlayerId{};
}

VoteDecision DecideVote(const Conversation& aCurrent, std::span<const JudgedRow> aRows,
                        const DialogueRequest& aRequest, std::span<const Talker> aParty, PlayerId aHost,
                        bool aSpeakerAlive, bool aCanSkip)
{
    const auto& [sender, vote] = aRequest;
    const bool same = aCurrent.speaker == vote.speaker;
    if (vote.action == DialogueAction::Force)
    {
        if (!InterruptsMenus(aCurrent, aRequest, aHost, aSpeakerAlive) || aParty.empty())
            return {};
        return {VoteResult::Start};
    }
    const auto member = std::ranges::find(aParty, sender, &Talker::player);
    if (member == aParty.end() || vote.player != member->body)
        return {};
    if (vote.action == DialogueAction::Talk)
    {
        if (!aSpeakerAlive || (aCurrent.turn.conversation != ActionId{} && !same))
            return {VoteResult::Busy};
        if (!same)
            return {VoteResult::Start};
        if (aCurrent.goodbye || Participating(aCurrent, sender))
            return {};
        return {VoteResult::Join};
    }
    if (!aSpeakerAlive || !same || !Participating(aCurrent, sender) ||
        vote.turn.conversation != aCurrent.turn.conversation)
        return {};
    if (vote.action == DialogueAction::Leave)
        return {VoteResult::Leave};
    if (vote.action == DialogueAction::Skip)
        return {aCanSkip && vote.turn.step == aCurrent.turn.step && vote.turn.response == aCurrent.turn.response
                    ? VoteResult::Skip
                    : VoteResult::Restore};
    if (vote.action != DialogueAction::Pick && vote.action != DialogueAction::Highlight)
        return {};
    if (vote.turn.step != aCurrent.turn.step || vote.turn.list != aCurrent.turn.list || vote.row >= aRows.size() ||
        vote.topic != aRows[vote.row].display.line.topic)
        return {vote.action == DialogueAction::Pick ? VoteResult::Restore : VoteResult::Ignore};
    if (vote.action == DialogueAction::Highlight)
        return {VoteResult::Highlight};

    const auto& [display, lines] = aRows[vote.row];
    for (size_t i = 0; i < display.eligible.size(); ++i)
        if (display.eligible[i] == sender)
            return {VoteResult::Pick, lines[i]};
    return {VoteResult::Private};
}

bool OfferLines(const DialogueReading& aReading)
{
    return aReading.active && !aReading.goodbye && (aReading.shown || !aReading.continued);
}

LineCause CauseOf(const Conversation& aCurrent, std::span<const Talker> aParty, const DialogueLine& aLine)
{
    const auto member = std::ranges::find(aParty, aCurrent.target, &Talker::player);
    return {aCurrent.turn.conversation, aCurrent.speaker, aCurrent.target,
            member == aParty.end() ? ActorLife{} : member->body, aLine.topic, aLine.info, aLine.quest,
            aCurrent.turn.step};
}
} // namespace Coop
