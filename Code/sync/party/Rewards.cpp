#include <party/Rewards.h>
#include <party/rules/Delivery.h>
#include <party/rules/Rewards.h>
#include <utility>

namespace Coop
{
void Rewards::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* request = MessageAs<NotifySheetRequest>(aNotice))
    {
        if (StartRepair(m_character, request->id, request->body, m_scripts))
        {
            m_scripts->requested = request->body;
            m_scripts->attempts = 0;
        }
        return;
    }
    const auto* next = MessageAs<NotifyStoryReward>(aNotice);
    if (!next)
        return;
    const auto last = m_pending.empty() ? m_finished : m_pending.back().through;
    const auto queue = QueueAward(m_character, next->id, next->reward, next->through, last);
    if (queue == AwardQueue::Personal)
        m_personal.push_back(*next);
    else if (queue == AwardQueue::Pending)
    {
        // A marked sheet may cover the repair. Never answer while the batch is incomplete.
        if (m_scripts)
            m_scripts->pendingReward = true;
        m_pending.push_back(*next);
    }
}

void Rewards::Personal(RewardPort& aPort, ActorLife aLocal, uint64_t aNow)
{
    const auto& direct = m_personal.front();
    const auto step = PlanPersonal(direct.picker, aLocal, m_personalRetry.next, aNow);
    if (step == PersonalStep::Wait)
        return;
    if (step == PersonalStep::Apply)
    {
        const auto result = RewardApplied(aPort.Apply(direct.reward, false, std::make_shared<std::atomic_bool>(false)),
                                          true, m_personalRetry, aNow);
        m_personalRetry = result.retry;
        if (result.step == RewardStep::Retry)
            return;
        if (result.warning)
            aPort.Warn(*result.warning, 0, direct.reward);
    }
    m_personal.pop_front();
    m_personalRetry = {};
}

bool Rewards::Finished(RewardPort& aPort, const Payloads::RewardDelivery& aNext, uint64_t aNow)
{
    const auto done = m_completed ? m_completed : std::make_shared<std::atomic_bool>(false);
    const auto result = m_completed ? RewardCompletion(done->load(), m_started, aNow)
                                    : RewardApplied(aPort.Apply(aNext.reward, aNext.quiet, done), false, m_retry, aNow);
    m_retry = result.retry;
    if (result.step == RewardStep::Await && !m_completed)
    {
        m_started = aNow;
        m_completed = done;
    }
    if (result.warning)
        aPort.Warn(*result.warning, aNext.through, aNext.reward);
    return result.step == RewardStep::Advance;
}

bool Rewards::Checkpoint(GameLoop, Payloads::CharacterUpdate& aReport, std::optional<ScriptFieldUpdate>& aPendingFields)
{
    const auto checkpoint = DecideCheckpoint(!m_pending.empty(), m_character, aReport.id,
                                             m_scripts ? m_scripts->requested : std::nullopt, aReport.body, m_waiting);
    if (!checkpoint.allow)
        return false;
    if (checkpoint.supersedeFields)
        aPendingFields.reset();
    if (checkpoint.clearRepair && m_scripts)
        m_scripts->requested.reset();
    if (checkpoint.mark)
    {
        aReport.through = m_finished;
        m_reported = aReport.body;
        m_waiting = false;
    }
    return true;
}

void Rewards::BetweenFrames(GameLoop, RewardPort& aPort, Session& aSession, ActorLife aLocal, uint64_t aNow)
{
    const auto pending = m_pending.empty() ? std::nullopt : std::optional{m_pending.front().through};
    const auto plan = PlanRewardFrame(aSession.AcceptingInput(), !m_personal.empty(), pending,
                                      m_finished, m_waiting, m_reported, aLocal, m_retry.next, aNow);
    if (!plan.NeedsPort() || !aPort.Available())
        return;
    if (plan.personal)
        Personal(aPort, aLocal, aNow);
    if (plan.work == RewardWork::Idle)
        return;

    SheetRead read = SheetRead::Final;
    const StoryReward empty{};
    const auto& reward = pending ? m_pending.front().reward : empty;
    if (plan.work == RewardWork::Apply && pending)
    {
        if (!Finished(aPort, m_pending.front(), aNow))
            return;
        m_finished = *pending;
        m_retry = {};
    }
    if (plan.work != RewardWork::Resample)
        read = AfterAward(reward, m_completed && m_completed->load(), m_pending.size());
    auto sheet = read == SheetRead::Skip ? std::nullopt : aPort.ReadSheet();
    const auto result = ReadAfterAward(read, reward, sheet ? &*sheet : nullptr, m_retry, aNow);
    m_retry = result.retry;
    if (result.step == RewardStep::Retry)
        return;
    if (result.warning)
        aPort.Warn(*result.warning, m_finished, reward);
    if (pending)
    {
        m_pending.pop_front();
        m_completed.reset();
        m_reported.reset();
        if (!m_pending.empty())
            return;
    }
    m_waiting = result.step == RewardStep::Defer;
    if (m_scripts)
        m_scripts->pendingReward = false;
    if (m_waiting || !sheet)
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
