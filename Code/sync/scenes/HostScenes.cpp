#include <Messages/SceneMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <scenes/HostScenes.h>
#include <scenes/ScenePort.h>
#include <scenes/rules/Screen.h>
#include <utility>

namespace Coop
{
void HostScenes::Send(PlayerId aAudience, const NotifyMessage& aMessage)
{
    if (aAudience == PlayerId{})
        m_output.Broadcast(aMessage);
    else
        m_output.SendTo(aAudience, aMessage);
}

void HostScenes::RefreshSharedImages(const ScreenImages& aImages)
{
    for (auto& [key, layers] : m_holders)
        if (key.first == PlayerId{})
            layers = RefreshImages(std::move(layers), aImages, m_presented);
    std::erase_if(m_holders, [](const auto& entry) { return entry.second.empty(); });
}

void HostScenes::Show(ScreenCall aCall, std::span<const PlayerId> aPlayers)
{
    const auto& cause = aCall.source.cause;
    if (!CanPresent(cause, m_host, aPlayers))
    {
        if (aCall.stack.number)
            m_replies.push_back({aCall.stack});
        return;
    }

    if (aCall.box)
    {
        const auto id = m_output.NewAction();
        const auto player = ScreenAudience(cause, m_host);
        const ScreenQuestion question{id, BoxChooser(cause, m_host), std::move(*aCall.box)};
        m_questions.emplace(id, Pending{question, player, aCall.stack});
        Send(player, MessageFrom<NotifyScreenQuestion>(question));
        return;
    }

    const auto owner = aCall.source.owner;
    if (LocalRestriction(cause, aCall.effect))
    {
        const auto id = m_output.NewAction();
        auto& held = m_restrictions.try_emplace(owner, ScreenChange{id, id, aCall.effect}).first->second;
        held.effect.flags |= aCall.effect.flags;
        return Send(m_host, MessageFrom<NotifyScreenChange>({id, held.holder, aCall.effect}));
    }
    auto* held = Find(m_restrictions, owner);
    const auto plan = DeliverScreen(aCall, m_host, held);
    const auto player = plan.player;
    if (plan.restriction)
    {
        held->effect.flags = *plan.restriction;
        Send(m_host, MessageFrom<NotifyScreenChange>({m_output.NewAction(), held->holder, aCall.effect}));
        if (!held->effect.flags)
            m_restrictions.erase(owner);
    }
    const auto id = m_output.NewAction();
    ScreenChange change{id, {}, std::move(aCall.effect)};
    // The world VM has already performed the host's part, including its synchronous return value.
    if (plan.stage != ScreenStageRoute::Ordinary)
    {
        if (plan.stage == ScreenStageRoute::Guests)
            m_output.Broadcast(MessageFrom<NotifyScreenChange>(change), m_host);
        else if (plan.stage == ScreenStageRoute::Player)
        {
            change.effect.target = plan.target;
            m_output.SendTo(player, MessageFrom<NotifyScreenChange>(change));
        }
        return;
    }
    if (m_port && plan.refresh)
        RefreshSharedImages(m_port->Images());
    if (plan.retain)
    {
        const auto key = std::pair{player, aCall.source.owner};
        auto& layers = m_holders[key];
        change.holder = layers.empty() ? id : layers.front().holder;
        layers = ChangeScreen(std::move(layers), change);
        if (layers.empty())
            m_holders.erase(key);
    }
    Send(player, MessageFrom<NotifyScreenChange>(change));
}

void HostScenes::Answer(GameLoop, PlayerId aSender, ScreenAnswer aAnswer)
{
    const auto found = m_questions.find(aAnswer.id);
    if (found == m_questions.end() || !AcceptAnswer(found->second.question, aSender, aAnswer))
        return;
    const auto& pending = found->second;
    if (pending.stack.number)
        m_replies.push_back({pending.stack, static_cast<int32_t>(aAnswer.button)});
    Send(pending.audience, MessageFrom<NotifyScreenAnswer>(aAnswer));
    m_questions.erase(found);
}

std::vector<uint32_t> HostScenes::CaptureImages(GameLoop) const
{
    return m_port ? CapturedImages(m_port->Images()) : std::vector<uint32_t>{};
}

void HostScenes::Join(GameLoop, PlayerId aPlayer, std::span<const uint32_t> aCaptured)
{
    const auto images = m_port ? m_port->Images() : ScreenImages{};
    RefreshSharedImages(images);
    const auto plan = JoiningScene(m_holders, m_host, aCaptured, images);
    for (const auto& held : plan.changes)
        m_output.SendTo(aPlayer, MessageFrom<NotifyScreenChange>(held));
    for (const auto form : plan.clear)
    {
        const auto id = m_output.NewAction();
        const ScreenEffect release{.op = ScreenOp::Image, .release = true, .form = form};
        m_output.SendTo(aPlayer, MessageFrom<NotifyScreenChange>({id, id, release}));
    }
    for (const auto& [id, pending] : m_questions)
        if (ShareQuestion(pending.audience))
            m_output.SendTo(aPlayer, MessageFrom<NotifyScreenQuestion>(pending.question));
}

void HostScenes::Leave(GameLoop, PlayerId aPlayer)
{
    std::erase_if(m_holders, [&](const auto& entry) { return DropScreen(entry.first.first, aPlayer); });
    std::erase_if(m_questions, [&](const auto& entry) {
        const auto step = EndQuestion(entry.second.audience, aPlayer, entry.second.stack.number);
        if (step == PendingQuestion::Retain)
            return false;
        if (step == PendingQuestion::Resume)
            m_replies.push_back({entry.second.stack});
        return true;
    });
}

std::vector<ScreenReply> HostScenes::Replies(bool aClosing)
{
    if (aClosing)
    {
        for (const auto& [id, pending] : m_questions)
            if (EndQuestion(pending.audience, {}, pending.stack.number) == PendingQuestion::Resume)
                m_replies.push_back({pending.stack});
        m_questions.clear();
    }
    return std::exchange(m_replies, {});
}
} // namespace Coop
