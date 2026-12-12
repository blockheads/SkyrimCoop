#include <Messages/SceneMessages.h>
#include <algorithm>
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
    if (const auto* change = MessageAs<NotifyScreenChange>(aNotice))
    {
        if (change->id > m_lastEffect && ValidScreenEffect(change->effect))
        {
            m_lastEffect = change->id;
            m_effects.push_back(*change);
        }
    }
    if (const auto* ask = MessageAs<NotifyScreenQuestion>(aNotice))
    {
        if (ask->id > m_lastQuestion && ValidBox(ask->box))
        {
            m_lastQuestion = ask->id;
            m_boxes.push_back({*ask});
        }
    }
    if (const auto* answer = MessageAs<NotifyScreenAnswer>(aNotice))
        for (auto& box : m_boxes)
            if (AcceptAnswer(box.question, box.question.chooser, *answer))
                box.result = *answer;
}

void Scenes::Press(Box& aBox, ScreenAnswer aChoice)
{
    if (!aBox.sent && !aBox.result && AcceptAnswer(aBox.question, m_session.Local(), aChoice))
    {
        aBox.sent = true;
        m_session.Send(MessageFrom<RequestScreenAnswer>(aChoice));
    }
}

void Scenes::ShowBox()
{
    if (m_boxes.empty())
        return;
    auto& box = m_boxes.front();
    const auto& question = box.question;
    if (!box.opened)
    {
        box.opened = true;
        if (!m_port || !m_port->Open(question))
            Press(box, {question.id, kNoButton});
        return;
    }
    if (box.result)
    {
        if (m_port)
        {
            m_port->Close(question.id);
            // A viewer can dismiss the local copy early. The chooser's answer still reaches them.
            if (question.chooser != m_session.Local() && box.result->button != kNoButton)
                m_port->Play({.op = ScreenOp::Notice, .text = question.box.buttons[box.result->button].label}, nullptr);
        }
        m_boxes.pop_front();
    }
    else if (m_port)
    {
        if (const auto answer = m_port->Poll())
            Press(box, *answer);
    }
}

void Scenes::BetweenFrames(GameLoop, HostScenes* apHost, const CopyView& aView, std::span<const ActorSource> aSources)
{
    if (!m_session.AcceptingInput())
        return;
    if (m_port)
    {
        for (const auto& change : std::exchange(m_effects, {}))
            m_screen->Change(*m_port, change);
        m_screen->Camera(*m_port, aView, aSources);
    }
    else
        m_effects.clear();
    ShowBox();
    if (apHost && m_port)
        for (const auto& reply : apHost->Replies(false))
            m_port->Resume(reply.stack, reply.button);
}

void Scenes::Shutdown(GameLoop, HostScenes* apHost, bool aReplaced)
{
    auto calls = m_input->Drain(true);
    auto boxes = std::exchange(m_boxes, {});
    m_effects.clear();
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
            m_port->Resume(call.stack, -1);
}
} // namespace Coop
