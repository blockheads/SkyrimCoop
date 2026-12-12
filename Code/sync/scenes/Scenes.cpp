#include <Messages/SceneMessages.h>
#include <algorithm>
#include <iterator>
#include <scenes/Scenes.h>
#include <scenes/rules/Screen.h>
#include <utility>

namespace Coop
{
void Scenes::Submit(GameLoop, HostScenes* apHost, std::span<const PlayerId> aPlayers)
{
    if (!m_session.AcceptingInput())
        return;
    for (auto& call : m_input->Drain(false))
    {
        if (apHost)
            apHost->Show(std::move(call), aPlayers);
        else if (!call.box && ScreenAudience(call.source.cause, m_session.Local()) == m_session.Local())
            m_effects.push_back({{}, ActionId{call.source.owner}, std::move(call.effect)});
    }
}

void Scenes::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (m_closed)
        return;
    if (const auto* change = MessageAs<NotifyScreenChange>(aNotice);
        change && change->id > m_lastEffect && ValidScreenEffect(change->effect))
    {
        m_lastEffect = change->id;
        m_effects.push_back(*change);
    }
    if (const auto* ask = MessageAs<NotifyScreenQuestion>(aNotice);
        ask && ask->id > m_lastQuestion && ValidBox(ask->box))
    {
        m_lastQuestion = ask->id;
        m_boxes.push_back({*ask});
    }
    if (const auto* answer = MessageAs<NotifyScreenAnswer>(aNotice))
        for (auto& box : m_boxes)
            if (AcceptAnswer(box.question, box.question.chooser, *answer))
                box.result = *answer;
}

void Scenes::ShowBox(const Conversation& aTalk)
{
    if (m_boxes.empty())
        return;
    auto& box = m_boxes.front();
    const auto& question = box.question;
    if (box.result)
    {
        if (m_port)
        {
            if (box.opened)
                m_port->Close(question.id);
            // A viewer can dismiss the local copy early. The chooser's answer still reaches them.
            if (question.chooser != m_session.Local())
            {
                const auto& answer = question.box.buttons[box.result->button].label;
                const auto text = box.opened ? answer : question.box.text + " " + answer;
                m_port->Play({.op = ScreenOp::Notice, .text = text}, nullptr);
            }
        }
        m_boxes.pop_front();
        return;
    }
    if (!m_port || box.sent)
        return;
    if (Interrupted(question, aTalk, m_session.Local()))
    {
        // ForceHide can hide the movie while leaving its callback in Skyrim's queue.
        if (std::exchange(box.opened, false))
            m_port->Close(question.id);
        const auto next = std::ranges::find_if(m_boxes, [&](const Box& pending) {
            return pending.result || !Interrupted(pending.question, aTalk, m_session.Local());
        });
        if (next != m_boxes.end())
            std::rotate(m_boxes.begin(), next, std::next(next));
        return;
    }
    if (!box.opened)
    {
        // Skyrim can refuse while a menu is busy. No button was pressed. Retry on the next frame.
        box.opened = m_port->Open(question);
        return;
    }
    if (question.chooser != m_session.Local())
        return;
    const auto choice = m_port->Poll();
    if (!choice || choice->id != question.id)
        return;
    if (!AcceptAnswer(question, m_session.Local(), *choice))
    {
        m_port->Close(question.id); // The local menu vanished. Keep the same question and stack.
        box.opened = false;
        return;
    }
    box.sent = true;
    m_session.Send(MessageFrom<RequestScreenAnswer>(*choice));
}

void Scenes::BetweenFrames(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources,
                           const std::function<bool(const Destination&)>& aMove)
{
    if (!m_session.AcceptingInput())
        return;
    if (m_port)
    {
        for (const auto& change : std::exchange(m_effects, {}))
        {
            const auto& effect = change.effect;
            if (StagesPlayer(effect.op) && effect.target != ActorLife{} && effect.target != aView.local)
                continue;
            if (effect.op == ScreenOp::Move)
            {
                if (m_moves.size() < 32)
                    m_moves.push_back(effect);
            }
            else
                m_screen->Change(*m_port, change);
        }
        // A vision can send both legs before the first native slot clears. Never block a control release.
        if (!m_moves.empty())
        {
            const auto& next = m_moves.front();
            if ((next.target != ActorLife{} && next.target != aView.local) || aMove(next.move) || ++m_attempts >= 180)
            {
                m_moves.pop_front();
                m_attempts = 0;
            }
        }
        m_screen->Scene(*m_port, aView);
        m_screen->Camera(*m_port, aView, aSources);
    }
    else
        m_effects.clear();
}

void Scenes::Questions(GameLoop, HostScenes* apHost, const Conversation& aTalk)
{
    if (!m_session.AcceptingInput())
        return;
    ShowBox(aTalk);
    if (apHost && m_port)
        for (const auto& reply : apHost->Replies(false))
        {
            m_port->Resume(reply.stack, reply.button);
            m_input->Resumed(reply.stack);
        }
}

void Scenes::Shutdown(GameLoop, HostScenes* apHost, bool aReplaced)
{
    if (std::exchange(m_closed, true))
        return;
    const auto calls = m_input->Drain(true);
    auto boxes = std::exchange(m_boxes, {});
    m_effects.clear();
    m_moves.clear();
    m_screen->Detach(aReplaced ? nullptr : m_port);
    if (m_port && !boxes.empty() && boxes.front().opened)
        m_port->Close(boxes.front().question.id);
    if (!m_port || !apHost || aReplaced)
        return;
    // The VM continues in solo. Finish outstanding latent calls exactly once, including undispatched ones.
    for (const auto& reply : apHost->Replies(true))
        m_port->Resume(reply.stack, reply.button);
    for (const auto& call : calls)
        if (call.stack.number)
            m_port->Resume(call.stack, kNoSelection);
}
} // namespace Coop
