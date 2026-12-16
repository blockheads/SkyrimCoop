#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <scripts/Scripts.h>
#include <scripts/rules/Waits.h>
#include <utility>

namespace Coop
{
ScriptPost ScriptCallbacks::WaitForStat(WaitingStack aStack, const ScriptCause& aCause, PlayerStat aCall)
{
    const auto view = View();
    const auto owner = aCause.line.player;
    aCall.body = aCause.line.character;
    const std::lock_guard lock(m_lock);
    if (m_closed)
        return *m_closed;
    if (!AdmitStat(*view, aStack, aCause, aCall, m_stats))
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
        if (!MatchStat(wait, aSender, aPlayer, aReply, aNow))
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
            const auto step = DeliverStat(*view, wait, aNow, m_input->m_closed);
            if (step.wait)
            {
                if (step.send)
                {
                    send.emplace_back(wait.owner, wait.call);
                    wait.sent = aNow;
                }
                ++it;
                continue;
            }
            if (step.resume)
                resume.emplace_back(wait.stack, step.value);
            if (step.expired)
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
        const auto observe = [&](bool aAttempted) {
            return RunStatCall(call, aView.local, m_port != nullptr, entry.result != nullptr,
                               entry.result && entry.result->done.load(), entry.started, aNow, aAttempted);
        };
        auto step = observe(false);
        if (step == StatStep::Ignore)
        {
            it = m_stats.erase(it);
            continue;
        }
        if (step == StatStep::Run)
        {
            entry.started = aNow;
            entry.result = std::make_shared<StatCompletion>();
            if (!m_port->RunStat(call, entry.result))
                entry.result.reset();
            step = observe(true);
        }
        StatResult reply{call.ticket, call.body};
        if (step == StatStep::Checkpoint || step == StatStep::Answer)
        {
            reply.value = entry.result->value;
            if (step == StatStep::Checkpoint)
                reply.stats = m_port->ReadStats();
        }
        else if (step == StatStep::Wait)
        {
            ++it;
            continue;
        }
        else if (step == StatStep::Failed)
            m_input->Dropped(BodyDrop::Stat);
        // For increments the host counts a missing or invalid checkpoint, including a refused VM call.
        m_session.Send(MessageFrom<RequestStatResult>(reply));
        it = m_stats.erase(it);
    }
}
} // namespace Coop
