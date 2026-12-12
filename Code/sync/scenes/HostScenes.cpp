#include <Messages/SceneMessages.h>
#include <algorithm>
#include <scenes/HostScenes.h>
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

void HostScenes::Show(ScreenCall aCall, std::span<const PlayerId> aPlayers)
{
    const auto& cause = aCall.source.cause;
    const auto player = ScreenAudience(cause, m_host);
    if ((cause.departed && !cause.story) ||
        (player != PlayerId{} && std::ranges::find(aPlayers, player) == aPlayers.end()))
    {
        if (aCall.stack.number)
            m_replies.push_back({aCall.stack});
        return;
    }

    const auto id = m_output.NewAction();
    if (aCall.box)
    {
        ScreenQuestion question{id, player == PlayerId{} ? m_host : player, std::move(*aCall.box)};
        m_questions.emplace(id, Pending{question, player, aCall.stack});
        Send(player, MessageFrom<NotifyScreenQuestion>(question));
        return;
    }

    ScreenChange change{id, {}, std::move(aCall.effect)};
    if (Lasting(change.effect.op))
    {
        const auto key = std::pair{player, aCall.source.owner};
        change.holder = m_holders.try_emplace(key, id).first->second;
        if (player == PlayerId{})
            m_shared = ChangeScreen(std::move(m_shared), change);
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
        m_replies.push_back({pending.stack, aAnswer.button == kNoButton ? -1 : static_cast<int32_t>(aAnswer.button)});
    Send(pending.audience, MessageFrom<NotifyScreenAnswer>(aAnswer));
    m_questions.erase(found);
}

void HostScenes::Join(GameLoop, PlayerId aPlayer)
{
    for (const auto& held : m_shared)
        m_output.SendTo(aPlayer, MessageFrom<NotifyScreenChange>(JoinScene(held)));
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

bool HostScenes::Waiting() const
{
    return !m_replies.empty() ||
           std::ranges::any_of(m_questions, [](const auto& entry) { return entry.second.stack.number != 0; });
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
