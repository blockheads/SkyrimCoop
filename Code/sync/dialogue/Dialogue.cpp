#include <Messages/ConversationMessages.h>
#include <algorithm>
#include <dialogue/Dialogue.h>
#include <dialogue/rules/Conversation.h>
#include <dialogue/rules/Lines.h>
#include <utility>

namespace Coop
{
void Dialogue::Vote(const DialogueVote& aVote)
{
    if (aVote.action == DialogueAction::Leave)
        m_leaving = aVote.turn.conversation;
    else if (aVote.action == DialogueAction::Talk && aVote.speaker == m_current.speaker)
        m_leaving = {};
    m_session.Send(MessageFrom<RequestDialogueVote>(aVote));
}

void Dialogue::Depart(GameLoop, ActorLife aLocal)
{
    // A guest's 40438 cannot end the host's manager. Leave this turn before its speaker unloads.
    if (Participating(m_current, m_session.Local()) && m_leaving != m_current.turn.conversation)
        Vote(MakeVote(m_current, aLocal, DialogueAction::Leave, 0));
    if (m_pPort && m_menu.opened != ActionId{})
        Hide();
    m_subtitle.reset();
    m_speech.clear();
}

bool Dialogue::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* update = MessageAs<NotifyConversation>(aNotice))
    {
        if (update->revision <= m_revision)
            return false;
        m_revision = update->revision;
        const auto& next = update->current;
        if (m_current.turn != next.turn || next.picked.empty())
            m_subtitle.reset();
        // Reliable votes are published in order. A changed list discards all outstanding moves.
        if (m_current.turn != next.turn || m_menu.pendingRow == next.highlight)
            m_menu.pendingRow.reset();
        m_current = next;
        m_menu.restore |= update->restore;
        return update->interrupt;
    }
    if (!m_pPort || !m_session.AcceptingInput())
        return false;
    if (const auto* speech = MessageAs<NotifyNpcSpeech>(aNotice); speech && ValidSpeech(*speech))
    {
        if (speech->speaker == m_current.speaker && !m_current.picked.empty())
        {
            if (speech->part == SpeechPart::Subtitle)
                m_subtitle = *speech;
            else
                m_subtitle.reset();
        }
        m_speech.push_back(*speech);
    }
    return false;
}

void Dialogue::Hide()
{
    m_pPort->Hide();
    m_menu = {};
}

void Dialogue::Drawn()
{
    DialogueDisplay display{m_current.speaker, m_current.turn};
    for (const auto& row : m_current.rows)
        display.topics.push_back(row.line.topic);
    m_pPort->Display(display);
    m_menu.drawn = m_current.turn;
    m_menu.rows = m_current.rows;
    m_menu.restore = false;
    m_menu.waiting = 0;
}

bool Dialogue::UpdateMenu(const DialogueScreen& aScreen)
{
    const auto id = m_current.turn.conversation;
    switch (DecideMenu(m_menu, m_current, aScreen, m_session.Local()))
    {
    case MenuStep::Hide:
        Hide();
        break;
    case MenuStep::Dismiss:
        if (m_menu.waiting % 30 == 0)
            m_pPort->Hide();
        return ++m_menu.waiting == 180;
    case MenuStep::Interrupt:
        if (m_menu.waiting % 30 == 0)
            m_pPort->CloseWindows();
        return ++m_menu.waiting == 180;
    case MenuStep::Suspend:
        if (m_menu.opened != ActionId{})
        {
            Hide();
            m_menu.interrupted = id;
        }
        break;
    case MenuStep::Hold:
        break;
    case MenuStep::Open:
        if (m_pPort->Open(m_current))
        {
            if (m_menu.opened != id)
                m_menu.waiting = 0;
            m_menu.opened = m_menu.interrupted = id;
            m_menu.pending = true;
            m_menu.drawn = {};
            m_menu.rows.clear();
            m_pPort->Display({m_current.speaker, m_current.turn});
        }
        else
            return ++m_menu.waiting == 180;
        break;
    case MenuStep::List: {
        const bool refill = m_menu.restore || !SameDrawing(m_menu.rows, m_current.rows);
        if (m_pPort->List(m_current, refill))
        {
            if (refill)
                m_menu.shared.reset();
            Drawn();
        }
        else
            return ++m_menu.waiting == 180;
        break;
    }
    case MenuStep::Answer:
        if (!m_pPort->Answer(m_current.picked))
            return ++m_menu.waiting == 180;
        // Reopening the movie overwrites its text with the greeting. Restore only the
        // current answer, never a voice or a subtitle already queued for this frame.
        if (m_menu.drawn.conversation == ActionId{} && m_subtitle &&
            std::ranges::find(m_speech, *m_subtitle) == m_speech.end())
            m_pPort->Hear(*m_subtitle);
        Drawn();
        break;
    case MenuStep::Listen:
        m_pPort->Listen();
        Drawn();
        break;
    case MenuStep::Wait:
        if (m_menu.pending || (aScreen.open && !aScreen.ready))
        {
            ++m_menu.waiting;
            if (m_menu.pending && m_menu.waiting % 60 == 0)
                m_menu.pending = false;
            return m_menu.waiting == 180;
        }
        if (m_menu.opened == id && id != ActionId{} && aScreen.open && aScreen.ready &&
            m_menu.drawn.response != m_current.turn.response)
            Drawn();
        break;
    }
    return false;
}

void Dialogue::Follow(const DialogueScreen& aScreen, ActorLife aLocal, bool aRemote)
{
    const auto move = DecideHighlight(m_menu, m_current, aScreen);
    m_menu.quiet = aScreen.cursor != m_menu.cursor ? 0 : std::min(m_menu.quiet + 1, 3u);
    m_menu.cursor = aScreen.cursor;
    m_menu.selected = aScreen.highlight;
    if (move == HighlightStep::Follow)
    {
        m_menu.shared = m_current.highlight;
        m_menu.followed = m_current.highlightChange;
        m_menu.selected = m_current.highlight;
        m_pPort->Highlight(m_current.highlight);
    }
    else if (move == HighlightStep::Share && aScreen.highlight)
    {
        if (aRemote)
            m_menu.pendingRow = aScreen.highlight;
        Vote(MakeVote(m_current, aLocal, DialogueAction::Highlight, *aScreen.highlight));
    }
}

bool Dialogue::Present(GameLoop, ActorLife aLocal, const Conversation* apHost)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return false;
    if (apHost && m_current != *apHost)
        m_current = *apHost;
    bool warn = false;
    if (m_leaving != m_current.turn.conversation || !Participating(m_current, m_session.Local()))
        m_leaving = {};
    if (m_leaving != ActionId{})
    {
        if (m_menu.opened != ActionId{})
            Hide();
    }
    else if (m_menu.opened != ActionId{} || Participating(m_current, m_session.Local()))
    {
        const auto screen = m_pPort->Screen();
        if (screen.open && m_menu.pending)
        {
            m_menu.waiting = 0;
            m_menu.pending = false;
        }
        const auto previous = m_menu.drawn;
        warn = UpdateMenu(screen);
        // The sampled cursor still belongs to the old drawing on a refill frame.
        if (m_menu.opened != ActionId{} && previous.list == m_menu.drawn.list && previous.step == m_menu.drawn.step)
            Follow(screen, aLocal, !apHost);
    }
    else
        m_menu = {};
    for (const auto& part : m_speech)
        m_pPort->Hear(part);
    m_speech.clear();
    return warn;
}

void Dialogue::Shutdown(GameLoop, bool aReplaced)
{
    if (auto* port = std::exchange(m_pPort, nullptr))
        port->Reset(aReplaced);
    m_current = {};
    m_subtitle.reset();
    m_speech.clear();
    m_menu = {};
}
} // namespace Coop
