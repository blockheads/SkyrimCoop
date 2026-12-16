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
        else if (GuestScreenCall(call, m_session.Local()))
            m_effects.push_back({{}, ActionId{call.source.owner}, std::move(call.effect)});
    }
}

void Scenes::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (m_closed)
        return;
    if (const auto* change = MessageAs<NotifyScreenChange>(aNotice);
        change && ReceiveScreen(*change, m_lastEffect))
    {
        m_lastEffect = change->id;
        m_effects.push_back(*change);
    }
    if (const auto* ask = MessageAs<NotifyScreenQuestion>(aNotice);
        ask && ReceiveQuestion(*ask, m_lastQuestion))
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
    const auto local = m_session.Local();
    const auto plan = ShowPrompt(box, aTalk, local, m_port != nullptr);
    if (plan.step == PromptStep::Answered)
    {
        if (m_port && plan.close)
            m_port->Close(question.id);
        if (m_port && plan.notice)
            m_port->Play(*plan.notice, nullptr);
        m_boxes.pop_front();
        return;
    }
    if (!m_port)
        return;
    if (plan.step == PromptStep::Interrupt)
    {
        box.opened = false;
        if (plan.close)
            m_port->Close(question.id);
        const auto next = std::ranges::find_if(m_boxes, [&](const ScreenPrompt& pending) {
            return ReadyPrompt(pending, aTalk, local);
        });
        if (next != m_boxes.end())
            std::rotate(m_boxes.begin(), next, std::next(next));
        return;
    }
    if (plan.step == PromptStep::Open)
    {
        box.opened = m_port->Open(question);
        return;
    }
    if (plan.step != PromptStep::Poll)
        return;
    const auto choice = m_port->Poll();
    const auto step = PollPrompt(question, local, choice);
    if (step == PromptStep::Reopen)
    {
        m_port->Close(question.id);
        box.opened = false;
    }
    if (step != PromptStep::Send || !choice)
        return;
    box.sent = true;
    m_session.Send(MessageFrom<RequestScreenAnswer>(*choice));
}

void Scenes::BetweenFrames(GameLoop aLoop, HostScenes* apScenes, const CopyView& aView,
                           std::span<const ActorSource> aSources, const MotionState* apHost)
{
    if (!m_session.AcceptingInput())
        return;
    if (m_port)
    {
        for (const auto& change : std::exchange(m_effects, {}))
        {
            const auto& effect = change.effect;
            if (!PresentEffect(effect, aView.local))
                continue;
            m_screen->Change(*m_port, change);
        }
        if (apScenes)
            apScenes->Presented(aLoop, m_lastEffect);
        m_screen->Scene(*m_port, aView, apHost);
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
    const auto exit = EndScene(apHost != nullptr, aReplaced);
    m_screen->Detach(exit == SceneExit::Replaced ? nullptr : m_port);
    if (m_port && !boxes.empty() && boxes.front().opened)
        m_port->Close(boxes.front().question.id);
    if (exit != SceneExit::Resume || !m_port || !apHost)
        return;
    // The VM continues in solo. Finish outstanding latent calls exactly once, including undispatched ones.
    for (const auto& reply : apHost->Replies(true))
        m_port->Resume(reply.stack, reply.button);
    for (const auto& call : calls)
        if (EndQuestion({}, {}, call.stack.number) == PendingQuestion::Resume)
            m_port->Resume(call.stack, kNoSelection);
}
} // namespace Coop
