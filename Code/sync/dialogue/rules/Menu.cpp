#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Menu.h>

namespace Coop
{
MenuStep DecideMenu(const DialogueMenuState& aMenu, const Conversation& aCurrent, const DialogueScreen& aScreen,
                    PlayerId aLocal)
{
    const auto id = aCurrent.turn.conversation;
    if (!Participating(aCurrent, aLocal) || (aMenu.opened != ActionId{} && aMenu.opened != id))
        return aMenu.opened != ActionId{} ? MenuStep::Hide : MenuStep::Wait;
    if (aScreen.otherMenu)
    {
        if (aCurrent.forced && aMenu.interrupted != id)
            return MenuStep::Interrupt;
        // Hiding the dialogue menu would close the training menu over it.
        return aScreen.training && aScreen.open && aMenu.opened == id ? MenuStep::Hold : MenuStep::Suspend;
    }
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
} // namespace Coop
