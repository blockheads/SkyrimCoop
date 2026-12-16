#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <scripts/Scripts.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>
#include <utility>

namespace Coop
{
ScriptPost ScriptCallbacks::WaitForStat(WaitingStack aStack, const ScriptCause& aCause, PlayerStat aCall)
{
    const auto view = View();
    const auto owner = aCause.line.player;
    aCall.body = aCause.line.character;
    const bool allowed = aStack.number && aStack.instance && aStack.vm && aCause.world == view->world &&
                         !aCause.departed && RemoteOwner(*view, owner, aCall.body) && ValidStat(aCall);
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return *m_closed;
    if (!allowed || m_stats.size() >= kMaxStatCalls ||
        std::ranges::find(m_stats, aStack, &StatWait::stack) != m_stats.end())
    {
        Dropped(BodyDrop::Stat);
        return ScriptPost::Refused;
    }
    aCall.ticket = ++m_ticket;
    m_stats.push_back({aStack, owner, std::move(aCall)});
    return ScriptPost::Queued;
}

StatKind Scripts::AnswerStat(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const StatResult& aReply,
                             uint64_t aNow)
{
    const std::lock_guard lock(m_input->m_lock);
    for (auto& wait : m_input->m_stats)
    {
        if (!wait.sent || wait.answer || StatExpired(aNow, *wait.sent) ||
            !AcceptStat(wait.call, aReply, wait.owner, aSender, aPlayer))
            continue;
        wait.answer = aReply.value;
        return wait.call.kind;
    }
    return StatKind::None;
}

void Scripts::HostStats(uint64_t aNow)
{
    const auto view = m_input->View();
    std::vector<std::pair<PlayerId, PlayerStat>> send;
    std::vector<std::pair<WaitingStack, std::optional<int32_t>>> resume;
    {
        // The VM can synchronously reenter. Only touch owned values under this lock.
        const std::lock_guard lock(m_input->m_lock);
        auto& waits = m_input->m_stats;
        for (auto it = waits.begin(); it != waits.end();)
        {
            auto& wait = *it;
            const bool expired = !wait.answer && wait.sent && StatExpired(aNow, *wait.sent);
            const bool active = !m_input->m_closed && RemoteOwner(*view, wait.owner, wait.call.body);
            if (active && !expired && !wait.answer)
            {
                if (!wait.sent)
                {
                    send.emplace_back(wait.owner, wait.call);
                    wait.sent = aNow;
                }
                ++it;
                continue;
            }
            if (m_input->m_closed != ScriptPost::Replaced)
            {
                std::optional<int32_t> value;
                if (wait.call.kind == StatKind::Query)
                    value = active ? wait.answer.value_or(0) : 0;
                resume.emplace_back(wait.stack, value);
            }
            if (expired && active)
                m_input->Dropped(BodyDrop::Stat);
            it = waits.erase(it);
        }
    }
    for (const auto& [player, call] : send)
        HostOutput(m_session).SendTo(player, MessageFrom<NotifyPlayerStat>(call));
    if (m_port)
        for (const auto& [stack, answer] : resume)
            m_port->ReturnNumber(stack, answer);
}

void Scripts::Stats(GameLoop, const CopyView& aView, uint64_t aNow)
{
    if (aView.here == aView.host)
        return HostStats(aNow);

    for (auto it = m_stats.begin(); it != m_stats.end();)
    {
        auto& entry = *it;
        const auto& call = entry.call;
        if (call.body != aView.local)
        {
            it = m_stats.erase(it);
            continue;
        }
        if (m_port && !entry.result)
        {
            entry.started = aNow;
            entry.result = std::make_shared<StatCompletion>();
            if (!m_port->RunStat(call, entry.result))
                entry.result.reset();
        }
        StatResult reply{call.ticket, call.body};
        if (m_port && entry.result && entry.result->done.load())
        {
            reply.value = entry.result->value;
            if (call.kind == StatKind::Increment)
                reply.stats = m_port->ReadStats();
        }
        else if (entry.result && !StatExpired(aNow, entry.started))
        {
            ++it;
            continue;
        }
        else if (call.kind != StatKind::Increment)
            m_input->Dropped(BodyDrop::Stat);
        // For increments the host counts a missing or invalid checkpoint, including a refused VM call.
        m_session.Send(MessageFrom<RequestStatResult>(reply));
        it = m_stats.erase(it);
    }
}
} // namespace Coop
