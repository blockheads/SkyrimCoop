#include <Messages/SceneMessages.h>
#include <algorithm>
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
    const auto player = EffectAudience(cause, m_host, aCall.effect.op);
    if (LocalRestriction(cause, aCall.effect))
    {
        const auto id = m_output.NewAction();
        auto& held = m_restrictions.try_emplace(owner, ScreenChange{id, id, aCall.effect}).first->second;
        held.effect.flags |= aCall.effect.flags;
        return Send(m_host, MessageFrom<NotifyScreenChange>({id, held.holder, aCall.effect}));
    }
    if (player == PlayerId{} && aCall.effect.op == ScreenOp::Controls && aCall.effect.release)
    {
        if (const auto it = m_restrictions.find(owner); it != m_restrictions.end())
        {
            auto& held = it->second;
            held.effect.flags &= ~aCall.effect.flags;
            Send(m_host, MessageFrom<NotifyScreenChange>({m_output.NewAction(), held.holder, aCall.effect}));
            if (!held.effect.flags)
                m_restrictions.erase(it);
        }
    }
    const auto id = m_output.NewAction();
    ScreenChange change{id, {}, std::move(aCall.effect)};
    // The world VM has already performed the host's part, including its synchronous return value.
    if (StagesPlayer(change.effect.op))
    {
        if (player == PlayerId{})
            m_output.Broadcast(MessageFrom<NotifyScreenChange>(change), m_host);
        else if (player != m_host)
        {
            change.effect.target = cause.line.character;
            m_output.SendTo(player, MessageFrom<NotifyScreenChange>(change));
        }
        return;
    }
    if (m_port && change.effect.op == ScreenOp::Image && player == PlayerId{})
        RefreshSharedImages(m_port->Images());
    if (Lasting(change.effect.op))
    {
        const auto key = std::pair{player, ScreenOwner(m_holders, player, aCall.source, change.effect)};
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

void HostScenes::Join(GameLoop, PlayerId aPlayer, std::span<const uint32_t> aCaptured, uint32_t aControls)
{
    const auto images = m_port ? m_port->Images() : ScreenImages{};
    RefreshSharedImages(images);
    ScreenLayers shared, personal;
    for (const auto& [key, layers] : m_holders)
    {
        if (key.first == PlayerId{})
            shared.insert(shared.end(), layers.begin(), layers.end());
        else if (key.first == m_host)
            personal.insert(personal.end(), layers.begin(), layers.end());
    }
    std::ranges::sort(shared, {}, &ScreenChange::id);
    for (const auto& held : shared)
        m_output.SendTo(aPlayer, MessageFrom<NotifyScreenChange>(JoinScene(held)));
    // After replay, the guest knows which locks outlived the transfer.
    if (aControls)
    {
        const auto id = m_output.NewAction();
        const ScreenEffect saved{.op = ScreenOp::SavedControls, .flags = aControls};
        m_output.SendTo(aPlayer, MessageFrom<NotifyScreenChange>({id, id, saved}));
    }
    for (const auto form : ImagesToClear(aCaptured, images, shared, personal))
    {
        const auto id = m_output.NewAction();
        const ScreenEffect release{.op = ScreenOp::Image, .release = true, .form = form};
        m_output.SendTo(aPlayer, MessageFrom<NotifyScreenChange>({id, id, release}));
    }
    for (const auto& [id, pending] : m_questions)
        if (pending.audience == PlayerId{})
            m_output.SendTo(aPlayer, MessageFrom<NotifyScreenQuestion>(pending.question));
}

void HostScenes::Leave(GameLoop, PlayerId aPlayer)
{
    std::erase_if(m_holders, [&](const auto& entry) { return entry.first.first == aPlayer; });
    std::erase_if(m_questions, [&](const auto& entry) {
        if (entry.second.audience != aPlayer)
            return false;
        if (entry.second.stack.number)
            m_replies.push_back({entry.second.stack});
        return true;
    });
}

std::vector<ScreenReply> HostScenes::Replies(bool aClosing)
{
    if (aClosing)
    {
        for (const auto& [id, pending] : m_questions)
            if (pending.stack.number)
                m_replies.push_back({pending.stack});
        m_questions.clear();
    }
    return std::exchange(m_replies, {});
}
} // namespace Coop
