#include <party/Rewards.h>
#include <party/rules/Rewards.h>
#include <utility>

namespace Coop
{
void Rewards::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* request = MessageAs<NotifySheetRequest>(aNotice))
    {
        if (m_scripts && request->id == m_character && m_scripts->requested != request->body)
        {
            m_scripts->requested = request->body;
            m_scripts->attempts = 0;
        }
        return;
    }
    const auto* next = MessageAs<NotifyStoryReward>(aNotice);
    if (!next || next->id != m_character || next->id == CharacterId{} || !ValidAward(next->reward))
        return;
    if (!next->through)
    {
        m_personal.push_back(*next);
        return;
    }
    const auto last = m_pending.empty() ? m_finished : m_pending.back().through;
    if (next->through > last)
    {
        // A marked sheet may cover the repair. Never answer while the batch is incomplete.
        if (m_scripts)
            m_scripts->pendingReward = true;
        m_pending.push_back(*next);
    }
}

void Rewards::Personal(RewardPort& aPort, ActorLife aLocal, uint64_t aNow)
{
    if (m_personal.empty() || aNow < m_personalRetry.next)
        return;
    const auto& direct = m_personal.front();
    if (direct.picker == aLocal && !aPort.Apply(direct.reward, false, std::make_shared<std::atomic_bool>(false)))
    {
        if (m_personalRetry.Retry(aNow))
            return;
        aPort.Warn(RewardProblem::Refused, 0, direct.reward);
    }
    m_personal.pop_front();
    m_personalRetry = {};
}

bool Rewards::Finished(RewardPort& aPort, const Payloads::RewardDelivery& aNext, uint64_t aNow)
{
    if (!m_completed)
    {
        auto done = std::make_shared<std::atomic_bool>(false);
        if (!aPort.Apply(aNext.reward, aNext.quiet, done))
        {
            if (m_retry.Retry(aNow))
                return false;
            aPort.Warn(RewardProblem::Refused, aNext.through, aNext.reward);
            return true;
        }
        m_started = aNow;
        m_completed = std::move(done);
        m_retry = {};
        return false;
    }
    if (m_completed->load())
        return true;
    if (AwaitReward(m_started, aNow))
        return false;
    aPort.Warn(RewardProblem::NoCompletion, aNext.through, aNext.reward);
    return true;
}

bool Rewards::Checkpoint(GameLoop, Payloads::CharacterUpdate& aReport)
{
    // Periodic checkpoints may see only part of a batch. Its last sheet covers those changes.
    if (!m_pending.empty())
        return false;
    if (m_scripts && aReport.id == m_character && m_scripts->requested == aReport.body)
        m_scripts->requested.reset();
    if (m_waiting && aReport.id == m_character)
    {
        aReport.through = m_finished;
        m_reported = aReport.body;
        m_waiting = false;
    }
    return true;
}

void Rewards::BetweenFrames(GameLoop, RewardPort& aPort, Session& aSession, ActorLife aLocal, uint64_t aNow)
{
    const bool outstanding = !m_pending.empty() || (m_finished && !m_waiting && m_reported != aLocal);
    if ((!outstanding && m_personal.empty()) || !aSession.AcceptingInput() || !aPort.Available())
        return;
    Personal(aPort, aLocal, aNow);
    if (!outstanding || aNow < m_retry.next)
        return;

    std::optional<CharacterSheet> sheet;
    if (!m_pending.empty())
    {
        const auto& next = m_pending.front();
        if (m_finished != next.through)
        {
            if (!Finished(aPort, next, aNow))
                return;
            m_finished = next.through;
            m_retry = {};
        }

        // A queued removal must settle before a later award can use that perk or spell.
        const bool verify = m_completed && m_completed->load() && IsRevocation(next.reward);
        if (verify || m_pending.size() == 1)
        {
            sheet = aPort.ReadSheet();
            if (!sheet || (verify && RevocationPending(next.reward, *sheet)))
            {
                if (m_retry.Retry(aNow))
                    return;
                aPort.Warn(sheet ? RewardProblem::StillPresent : RewardProblem::Unreadable, next.through, next.reward);
            }
        }
        m_pending.pop_front();
        m_completed.reset();
        m_retry = {};
        m_reported.reset();
        if (!m_pending.empty())
            return;
    }
    else
    {
        // The owning character survived a life change. Report it again without replaying the gain.
        sheet = aPort.ReadSheet();
        if (!sheet)
        {
            if (m_retry.Retry(aNow))
                return;
            aPort.Warn(RewardProblem::Unreadable, m_finished, {});
        }
        m_retry = {};
    }
    // No fabricated sheet. The next ordinary checkpoint can carry this cursor.
    m_waiting = !sheet;
    if (m_scripts)
        m_scripts->pendingReward = false;
    if (!sheet)
        return;
    RequestCharacterSheet report;
    report.id = m_character;
    report.body = aLocal;
    report.sheet = std::move(*sheet);
    report.through = m_finished;
    aSession.Send(report);
    if (m_scripts)
        m_scripts->reward = std::move(report.sheet.personal.scripts);
    m_reported = aLocal;
}
} // namespace Coop
