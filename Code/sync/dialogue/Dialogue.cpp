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
    const auto step = DepartingTalker(m_current, m_session.Local(), m_leaving, m_menu.opened);
    if (step.leave)
        Vote(MakeVote(m_current, aLocal, DialogueAction::Leave, 0));
    if (m_pPort && step.hide)
        Hide();
    m_subtitle.reset();
    m_speech.clear();
}

bool Dialogue::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* update = MessageAs<NotifyConversation>(aNotice))
    {
        const auto step = NoticeTurn(*update, m_revision, m_current.turn, m_menu.pendingRow);
        if (!step.accept)
            return false;
        m_revision = update->revision;
        const auto& next = update->current;
        if (step.clearSubtitle)
            m_subtitle.reset();
        // Reliable votes are published in order. A changed list discards all outstanding moves.
        if (step.clearHighlight)
            m_menu.pendingRow.reset();
        m_current = next;
        m_menu.restore |= update->restore;
        return update->interrupt;
    }
    if (!m_pPort || !m_session.AcceptingInput())
        return false;
    if (const auto* speech = MessageAs<NotifyNpcSpeech>(aNotice))
    {
        const auto step = NoticeSpeech(*speech, m_current);
        if (step == SubtitleStep::Ignore)
            return false;
        if (step == SubtitleStep::Save)
            m_subtitle = *speech;
        else if (step == SubtitleStep::Clear)
            m_subtitle.reset();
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
    const auto step = DecideMenu(m_menu, m_current, aScreen, m_session.Local());
    const auto wait = [&] {
        const auto plan = WaitForMenu(m_menu, m_current, aScreen, step);
        if (plan.retry)
        {
            if (step == MenuStep::Dismiss)
                m_pPort->Hide();
            else
                m_pPort->CloseWindows();
        }
        m_menu.waiting = plan.waiting;
        m_menu.pending = plan.pending;
        if (plan.acceptDrawing)
            Drawn();
        return plan.warn;
    };
    switch (step)
    {
    case MenuStep::Hide:
        Hide();
        break;
    case MenuStep::Dismiss:
    case MenuStep::Interrupt:
    case MenuStep::Wait:
        return wait();
    case MenuStep::Suspend:
        if (m_menu.opened != ActionId{})
        {
            Hide();
            m_menu.interrupted = id;
        }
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
            return wait();
        break;
    case MenuStep::List: {
        const bool refill = RefillChoices(m_menu, m_current);
        if (m_pPort->List(m_current, refill))
        {
            if (refill)
                m_menu.shared.reset();
            Drawn();
        }
        else
            return wait();
        break;
    }
    case MenuStep::Answer:
        if (!m_pPort->Answer(m_current.picked))
            return wait();
        // Reopening the movie overwrites its text with the greeting. Restore only the
        // current answer, never a voice or a subtitle already queued for this frame.
        if (m_subtitle && ReplaySubtitle(m_menu.drawn, m_subtitle, m_speech))
            m_pPort->Hear(*m_subtitle);
        Drawn();
        break;
    case MenuStep::Listen:
        m_pPort->Listen();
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
    const auto frame = PresentDialogue(m_current, m_session.Local(), m_leaving, m_menu.opened);
    if (frame == DialogueFrame::Hide)
        Hide();
    else if (frame == DialogueFrame::Reset)
    {
        m_leaving = {};
        m_menu = {};
    }
    else if (frame == DialogueFrame::Update)
    {
        m_leaving = {};
        const auto screen = m_pPort->Screen();
        if (screen.open && m_menu.pending)
        {
            m_menu.waiting = 0;
            m_menu.pending = false;
        }
        const auto previous = m_menu.drawn;
        warn = UpdateMenu(screen);
        // The sampled cursor still belongs to the old drawing on a refill frame.
        if (FollowDrawing(m_menu.opened, previous, m_menu.drawn))
            Follow(screen, aLocal, !apHost);
    }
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
