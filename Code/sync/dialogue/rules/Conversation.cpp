#include <algorithm>
#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Lines.h>

namespace Coop
{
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
        if (sender != aHost || !aSpeakerAlive || aParty.empty() || (same && aCurrent.forced) ||
            (vote.greeting && !PluginLine(vote.greeting)))
            return {};
        return {VoteResult::Force};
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

DialogueArrival ArrivingTalker(const Conversation& aCurrent, PlayerId aPlayer, bool aAlive)
{
    if (aCurrent.turn.conversation == ActionId{})
        return DialogueArrival::Ignore;
    if (aAlive && aCurrent.forced && !aCurrent.goodbye && !Participating(aCurrent, aPlayer))
        return DialogueArrival::Join;
    return DialogueArrival::Notify;
}

Conversation OpenConversation(ActionId aId, const DialogueRequest& aRequest, std::span<const Talker> aParty)
{
    const auto& [sender, vote] = aRequest;
    Conversation current{{aId, 1}, vote.speaker};
    current.forced = vote.action == DialogueAction::Force;
    if (current.forced)
    {
        current.greeting = vote.greeting;
        for (const auto& member : aParty)
            current.participants.push_back(member.player);
    }
    else
    {
        current.target = sender;
        current.participants.push_back(sender);
    }
    return current;
}

std::optional<DialogueParticipants> RefreshTalkers(const Conversation& aCurrent, std::span<const Talker> aParty,
    const DialogueReading& aReading, std::optional<uint32_t> aSkipped)
{
    if (!aReading.active)
        return {};
    DialogueParticipants result;
    for (const auto player : aCurrent.participants)
        if (std::ranges::find(aParty, player, &Talker::player) != aParty.end())
            result.players.push_back(player);
    if (result.players.empty())
        return {};
    result.retarget = std::ranges::find(result.players, aCurrent.target) == result.players.end();
    result.canSkip = aReading.canSkip && aSkipped != aReading.response;
    return result;
}

SpeakerStep CheckSpeaker(const Conversation& aCurrent, const ActorFacts& aSpeaker)
{
    if (aCurrent.turn.conversation == ActionId{})
        return SpeakerStep::Ignore;
    if (aSpeaker.body != aCurrent.speaker || !aSpeaker.alive)
        return SpeakerStep::Finish;
    return SpeakerStep::Refresh;
}

bool RefreshBeforeVote(const Conversation& aCurrent, const DialogueVote& aVote)
{
    return aVote.action == DialogueAction::Pick && aCurrent.turn.conversation != ActionId{};
}

bool SpeakerForVote(const DialogueVote& aVote, const ActorFacts& aSpeaker, PlayerId aHost)
{
    return aSpeaker.alive && !aSpeaker.player && aSpeaker.body == aVote.speaker && aSpeaker.owner == aHost;
}

std::optional<NpcSpeech> RelaySpeech(NpcSpeech aSpeech, const ActorFacts& aSpeaker, PlayerId aHost, ActorLife aCurrent)
{
    if (aSpeaker.body != aSpeech.speaker || aSpeaker.player || aSpeaker.owner != aHost || !ValidSpeech(aSpeech))
        return {};
    if (aSpeech.part == SpeechPart::Subtitle && aSpeech.speaker == aCurrent)
        aSpeech.force = true;
    return aSpeech;
}
} // namespace Coop
