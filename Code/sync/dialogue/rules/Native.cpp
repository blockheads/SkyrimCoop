#include <algorithm>
#include <copy/CopyTypes.h>
#include <dialogue/DialogueTypes.h>

namespace Coop
{
bool DialogueRoster::Current(const CopyView& aView, std::span<const ActorSource> aSources, ActorLife aSpeaking) const
{
    if (speaking != aSpeaking)
        return false;
    if (world != aView.world || player != aView.local || aSources.size() != sources.size())
        return false;
    for (const auto& source : aSources)
    {
        const auto it = sources.find(source.body.actor);
        if (it == sources.end() || it->second.body != source.body || it->second.form != source.form ||
            it->second.handle != source.handle)
            return false;
    }
    size_t copyCount = 0, playerCount = 1;
    for (const auto& [id, row] : aView.actors)
    {
        if (row.binding && row.binding->body == row.record.actor.body)
        {
            const auto it = copies.find(id);
            if (it == copies.end() || it->second != *row.binding)
                return false;
            ++copyCount;
        }
        if (row.record.player && row.record.owner != aView.here && !row.record.actor.state.dead && row.binding &&
            row.binding->body == row.record.actor.body)
        {
            const auto it = players.find(row.record.owner);
            if (it == players.end() || it->second != row.record.actor.body)
                return false;
            ++playerCount;
        }
    }
    return copyCount == copies.size() && playerCount == players.size();
}

DialogueRoster DialogueRoster::Bind(const CopyView& aActors, std::span<const ActorSource> aSources, ActorLife aSpeaking)
{
    DialogueRoster roster;
    roster.world = aActors.world;
    roster.local = aActors.here;
    roster.host = aActors.host;
    roster.player = aActors.local;
    roster.speaking = aSpeaking;
    roster.players.emplace(aActors.here, aActors.local);
    for (const auto& source : aSources)
        roster.sources.emplace(source.body.actor, source);
    for (const auto& [id, row] : aActors.actors)
    {
        if (row.binding && row.binding->body == row.record.actor.body)
            roster.copies.emplace(id, *row.binding);
        if (row.record.player && !row.record.actor.state.dead && row.binding &&
            row.binding->body == row.record.actor.body)
            roster.players.emplace(row.record.owner, row.record.actor.body);
    }
    return roster;
}

bool DialogueRoster::HasPlayer(std::optional<ActorKey> aKey) const
{
    return aKey && aKey->world == world &&
           std::ranges::any_of(players, [&](const auto& aRow) { return aRow.second == aKey->body; });
}

bool DialogueRoster::SuppressNpcDialogue(bool aCanAct, const DialogueRoster* apRoster, bool aLocal,
                                         std::optional<ActorKey> aKey)
{
    return aCanAct && apRoster && !aLocal && apRoster->HasPlayer(aKey);
}

TalkActivation TalkTarget::Decide(const DialogueRoster& aRoster, ActorLife aBody, const LineCause* apTarget,
                                  const TalkTarget* apActor, std::optional<bool> aCanTalk)
{
    if (aBody.actor == SubjectId{})
        return TalkActivation::Native;
    if ((apTarget ? apTarget->speaker : aRoster.speaking) == aBody)
        return TalkActivation::Vote;
    if (aRoster.local == aRoster.host)
        return TalkActivation::Native;
    if (!apActor)
        return TalkActivation::Inspect;
    if (!apActor->process || apActor->dead || apActor->combat || apActor->sneaking)
        return TalkActivation::Native;
    if (!aCanTalk)
        return TalkActivation::CheckTalk;
    return *aCanTalk ? TalkActivation::Vote : TalkActivation::Native;
}

LineStep LineRun::Enter(bool aStarting, bool aMirror, bool aCanAct, bool aHandle)
{
    if (DialogueWindow::Start(aStarting, aMirror).mirror)
        return LineStep::Suppress;
    return aCanAct && aHandle ? LineStep::Resolve : LineStep::Native;
}

LineRun LineRun::Decide(int32_t aStage, uint32_t aHandle, uint32_t aInfo, uint32_t aForm, bool aSpeaker,
                        ActorMode aMode, const LineSource* apCurrent, const LineSource* apBegun)
{
    if (aSpeaker && aMode != ActorMode::Local)
        return {LineStep::Suppress};
    // The picker can leave while 35284 still owes this line its end fragment.
    const bool previous = aStage == 1 && apBegun && apBegun->speaker.handle == aHandle && apBegun->cause.info == aInfo;
    const auto* target = previous ? apBegun : apCurrent;
    if (!aSpeaker || !target || aHandle != target->speaker.handle || aForm != target->speaker.form)
        return {LineStep::Native, previous};
    return {LineStep::Attribute, previous, aStage == 0};
}

TopicBuild TopicBuild::Candidates(std::vector<uint32_t> aCalls, std::span<const TopicOption> aOptions, bool aContinued)
{
    TopicBuild result{{}, aContinued};
    for (const auto& option : aOptions)
    {
        std::erase(aCalls, option.topic);
        if (!option.hidden)
            result.topics.push_back(option.topic);
    }
    // A topic rejected for the host can still be in another character's list.
    result.topics.insert(result.topics.end(), aCalls.begin(), aCalls.end());
    return result;
}

bool TopicBuild::NeedsSeed(bool aStarting, bool aList, bool aEmpty) const
{
    return aStarting && !continued && !topics.empty() && aList && aEmpty;
}

const DialogueLine* TopicBuild::Seed(std::span<const LineForPlayer> aLines)
{
    return aLines.empty() ? nullptr : &aLines.front().line;
}

bool TopicBuild::KeepSpeaker(bool aProcess, bool aDead, bool aCombat, bool aShut)
{
    return aProcess && !aDead && !aCombat && !aShut;
}

TopicList TopicBuild::CheckList(bool aShown, bool aJudged, bool aLines, std::optional<bool> aOptions)
{
    if (!aShown || !aJudged || aLines)
        return TopicList::Keep;
    if (!aOptions)
        return TopicList::Inspect;
    return *aOptions ? TopicList::Keep : TopicList::Close;
}

bool DialogueRoster::Mirror() const
{
    return host != local;
}

bool DialogueRoster::Receive(const NpcSpeech& aSpeech) const
{
    return Mirror() && copies.contains(aSpeech.speaker.actor);
}

SpeechRoute SpeechCapture::Route(ActorMode aMode, const DialogueRoster* apRoster, bool aPlayer)
{
    if (aMode != ActorMode::Local)
        return SpeechRoute::Suppress;
    return apRoster && !apRoster->Mirror() && !aPlayer ? SpeechRoute::Identify : SpeechRoute::Native;
}

SpeechCapture SpeechCapture::Decide(ActorLife aActor, const LineCause* apTarget, bool aText)
{
    return {apTarget && aActor == apTarget->speaker, aActor.actor != SubjectId{} && aText};
}

bool CanHear(SpeechPart aPart, bool aProcess, bool aModel)
{
    return aPart == SpeechPart::Subtitle || (aProcess && aModel);
}

bool SpeechCapture::Play(ActorMode aMode, bool aPlayer)
{
    return aMode == ActorMode::Copy && !aPlayer;
}

bool DialogueDisplay::HoldsProgress() const
{
    return !topics.empty();
}

DialogueWindow DialogueWindow::Start(bool aStarting, bool aMirror)
{
    return {aStarting, aStarting && aMirror};
}

bool DialogueWindow::Show(uint32_t aManagerSpeaker, uint32_t aSpeaker, bool aGoodbye)
{
    return aManagerSpeaker == aSpeaker && !aGoodbye;
}

DialogueClose DialogueWindow::Close(bool aRequested, bool aDisplay, bool aTarget, std::optional<bool> aOtherWindows)
{
    if (aRequested)
        return DialogueClose::Consume;
    if (!aDisplay && !aTarget)
        return DialogueClose::Native;
    if (!aOtherWindows)
        return DialogueClose::CheckWindows;
    return *aOtherWindows ? DialogueClose::Consume : DialogueClose::Leave;
}

DialoguePress DialogueWindow::Submit(bool aInput, bool aCanAct, bool aRoster, bool aDisplay, bool aMirror,
                                     bool aClosing)
{
    if (!aInput)
        return aDisplay || aMirror || aClosing ? DialoguePress::Consume : DialoguePress::Native;
    return aCanAct && aRoster && aDisplay && !aClosing ? DialoguePress::Vote : DialoguePress::Consume;
}

MenuPick DialogueWindow::Selection(std::optional<double> aIndex, bool aInput)
{
    if (aIndex && *aIndex >= 0 && *aIndex < kDialogueRows)
        return {DialoguePress::Vote, static_cast<uint32_t>(*aIndex)};
    return {aInput ? DialoguePress::Consume : DialoguePress::Native};
}
} // namespace Coop
