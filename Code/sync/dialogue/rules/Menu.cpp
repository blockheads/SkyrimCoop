#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Menu.h>
#include <dialogue/rules/Lines.h>
#include <algorithm>

namespace Coop
{
MenuStep DecideMenu(const DialogueMenuState& aMenu, const Conversation& aCurrent, const DialogueScreen& aScreen,
                    PlayerId aLocal)
{
    const auto id = aCurrent.turn.conversation;
    if (!Participating(aCurrent, aLocal) || (aMenu.opened != ActionId{} && aMenu.opened != id))
        return aMenu.opened != ActionId{} ? MenuStep::Hide : MenuStep::Wait;
    if (aScreen.otherMenu)
        return aCurrent.forced && aMenu.interrupted != id ? MenuStep::Interrupt : MenuStep::Suspend;
    if (!aScreen.open)
        return aCurrent.goodbye || aMenu.pending ? MenuStep::Wait : MenuStep::Open;
    if (aMenu.opened != id)
        return MenuStep::Dismiss;
    if (!aScreen.ready)
        return MenuStep::Wait;
    if (!aCurrent.rows.empty() &&
        (aMenu.restore || aMenu.drawn.list != aCurrent.turn.list || aMenu.drawn.step != aCurrent.turn.step))
        return MenuStep::List;
    const bool showPick = !aCurrent.picked.empty() && (aMenu.restore || aMenu.drawn.step != aCurrent.turn.step);
    if (aCurrent.rows.empty() && (!aMenu.rows.empty() || showPick))
        return MenuStep::Answer;
    if (aCurrent.rows.empty() &&
        (aMenu.restore || aMenu.drawn.conversation != id || aMenu.drawn.response != aCurrent.turn.response))
        return MenuStep::Listen;
    return MenuStep::Wait;
}

HighlightStep DecideHighlight(const DialogueMenuState& aMenu, const Conversation& aCurrent,
                              const DialogueScreen& aScreen)
{
    if (!aScreen.highlight || *aScreen.highlight >= aCurrent.rows.size() || aMenu.drawn.list != aCurrent.turn.list ||
        aMenu.drawn.step != aCurrent.turn.step || aScreen.otherMenu || !aScreen.open)
        return HighlightStep::Ignore;
    // A fresh key or wheel move takes priority over an echo of the previous one.
    if (aMenu.shared && aMenu.selected && aMenu.selected != aScreen.highlight && aMenu.cursor == aScreen.cursor &&
        aMenu.quiet >= 2)
        return HighlightStep::Share;
    if (aMenu.pendingRow)
        return HighlightStep::Ignore;
    if (aMenu.shared != aCurrent.highlight || aMenu.followed != aCurrent.highlightChange)
        return HighlightStep::Follow;
    return HighlightStep::Ignore;
}

DialogueVote MakeVote(const Conversation& aCurrent, ActorLife aLocal, DialogueAction aAction, uint32_t aRow)
{
    return {aAction,       aLocal, aCurrent.speaker,
            aCurrent.turn, aRow,   aRow < aCurrent.rows.size() ? aCurrent.rows[aRow].line.topic : 0};
}

DialogueDeparture DepartingTalker(const Conversation& aCurrent, PlayerId aPlayer, ActionId aLeaving, ActionId aOpened)
{
    return {Participating(aCurrent, aPlayer) && aLeaving != aCurrent.turn.conversation, aOpened != ActionId{}};
}

DialogueRevision NoticeTurn(const ConversationUpdate& aUpdate, ActionId aRevision, const DialogueTurn& aTurn,
                            std::optional<uint32_t> aPendingRow)
{
    const auto& next = aUpdate.current;
    return {aUpdate.revision > aRevision, aTurn != next.turn || next.picked.empty(),
            aTurn != next.turn || aPendingRow == next.highlight};
}

SubtitleStep NoticeSpeech(const NpcSpeech& aSpeech, const Conversation& aCurrent)
{
    if (!ValidSpeech(aSpeech))
        return SubtitleStep::Ignore;
    if (aSpeech.speaker != aCurrent.speaker || aCurrent.picked.empty())
        return SubtitleStep::Keep;
    return aSpeech.part == SpeechPart::Subtitle ? SubtitleStep::Save : SubtitleStep::Clear;
}

DialogueWait WaitForMenu(const DialogueMenuState& aMenu, const Conversation& aCurrent,
                         const DialogueScreen& aScreen, MenuStep aStep)
{
    if (aStep == MenuStep::Wait && !aMenu.pending && (!aScreen.open || aScreen.ready))
    {
        const auto id = aCurrent.turn.conversation;
        const bool drawn = aMenu.opened == id && id != ActionId{} && aScreen.open && aScreen.ready &&
                           aMenu.drawn.response != aCurrent.turn.response;
        return {aMenu.waiting, false, false, false, drawn};
    }
    const auto count = aMenu.waiting + 1;
    const bool retry = (aStep == MenuStep::Dismiss || aStep == MenuStep::Interrupt) && aMenu.waiting % 30 == 0;
    return {count, aMenu.pending && (aStep != MenuStep::Wait || count % 60 != 0), retry, count == 180};
}

bool RefillChoices(const DialogueMenuState& aMenu, const Conversation& aCurrent)
{
    return aMenu.restore || !SameDrawing(aMenu.rows, aCurrent.rows);
}

bool ReplaySubtitle(DialogueTurn aDrawn, const std::optional<NpcSpeech>& aSubtitle, std::span<const NpcSpeech> aQueued)
{
    return aDrawn.conversation == ActionId{} && aSubtitle && std::ranges::find(aQueued, *aSubtitle) == aQueued.end();
}

DialogueFrame PresentDialogue(const Conversation& aCurrent, PlayerId aLocal, ActionId aLeaving, ActionId aOpened)
{
    const bool participant = Participating(aCurrent, aLocal);
    if (aLeaving != ActionId{} && aLeaving == aCurrent.turn.conversation && participant)
        return aOpened == ActionId{} ? DialogueFrame::Leave : DialogueFrame::Hide;
    return aOpened != ActionId{} || participant ? DialogueFrame::Update : DialogueFrame::Reset;
}

bool FollowDrawing(ActionId aOpened, DialogueTurn aPrevious, DialogueTurn aDrawn)
{
    return aOpened != ActionId{} && aPrevious.list == aDrawn.list && aPrevious.step == aDrawn.step;
}
} // namespace Coop
