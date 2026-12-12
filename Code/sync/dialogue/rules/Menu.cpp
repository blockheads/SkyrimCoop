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
        return aCurrent.forced && aMenu.interrupted != id ? MenuStep::Interrupt : MenuStep::Suspend;
    if (!aScreen.open)
        return aCurrent.goodbye || aMenu.pending ? MenuStep::Wait : MenuStep::Open;
    if (aMenu.opened != id || !aScreen.ready)
        return MenuStep::Wait;
    if (!aCurrent.rows.empty() && (aMenu.restore || aMenu.drawn.list != aCurrent.turn.list ||
                                   aMenu.drawn.step != aCurrent.turn.step))
        return MenuStep::List;
    const bool showPick = !aCurrent.picked.empty() && (aMenu.restore || aMenu.drawn.step != aCurrent.turn.step);
    if (aCurrent.rows.empty() && (!aMenu.rows.empty() || showPick))
        return MenuStep::Answer;
    return MenuStep::Wait;
}

HighlightStep DecideHighlight(const DialogueMenuState& aMenu, const Conversation& aCurrent,
                              const DialogueScreen& aScreen)
{
    if (!aScreen.highlight || *aScreen.highlight >= aCurrent.rows.size() || aMenu.drawn.list != aCurrent.turn.list ||
        aMenu.drawn.step != aCurrent.turn.step || aScreen.otherMenu || !aScreen.open)
        return HighlightStep::Ignore;
    if (aMenu.shared != aCurrent.highlight)
        return HighlightStep::Follow;
    // The SWF reports rollover up to two frames after the mouse moves.
    if (aMenu.selected != aScreen.highlight && aMenu.cursor == aScreen.cursor && aMenu.quiet >= 2)
        return HighlightStep::Share;
    return HighlightStep::Ignore;
}

DialogueVote MakeVote(const Conversation& aCurrent, ActorLife aLocal, DialogueAction aAction, uint32_t aRow)
{
    return {aAction, aLocal, aCurrent.speaker, aCurrent.turn, aRow,
            aRow < aCurrent.rows.size() ? aCurrent.rows[aRow].line.topic : 0};
}
} // namespace Coop
