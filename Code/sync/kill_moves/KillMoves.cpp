#include <Messages/CopyMessages.h>
#include <Messages/PairMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <kill_moves/KillMoves.h>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

namespace Coop
{
KillMoves::KillMoves(Session& aSession, ActorLife aLocal, KillMovePort* apPort)
    : m_session(aSession), m_local(aLocal), m_pPort(apPort)
{
    Publish();
}

bool KillMoves::Inbox::Post(PairReport aReport)
{
    std::lock_guard guard(lock);
    const auto current = view.Read();
    if (!current)
        return false;
    if (const auto* task = std::get_if<QueuedKill>(&aReport); task && !PermitTask(*current, *task))
        return false;
    pending.push_back(std::move(aReport));
    return true;
}

std::vector<PairReport> KillMoves::Inbox::Drain()
{
    std::lock_guard guard(lock);
    return std::exchange(pending, {});
}

bool KillMoves::Inbox::Empty() const
{
    std::lock_guard guard(lock);
    return pending.empty();
}

bool KillMoves::Settled() const
{
    return m_runs.empty() && m_jobs.empty() && m_deaths.empty() && m_awards.empty() && m_input->Empty() &&
           std::ranges::none_of(m_swings, [](const auto& aRow) { return !aRow.second.closed; });
}

bool KillMoves::Eligible(const ActorFacts& aActor) const
{
    if (!m_pPort)
        return true;
    if (!m_input->Read() || !m_session.AcceptingInput())
        return false;
    if (aActor.player)
        return true;
    const auto seen = m_pPort->Eligibility(aActor.body);
    return EligibleNpc(m_session.World(), aActor.body, seen);
}

void KillMoves::Hold(const Pair& aPair)
{
    // The host receives its own notice on the next drain. Protect the victim now,
    // without starting the action ahead of that ordered grant.
    auto& run = m_runs[aPair.id];
    run.pair = aPair;
    run.awaitingNotice = true;
    Publish();
}

void KillMoves::Withdraw(ActionId aPair)
{
    if (auto* run = Find(m_runs, aPair))
    {
        run->releasing = true;
        Publish();
    }
}

bool KillMoves::Select(GameLoop, const Attack& aAttack, PairSource aSource, const ActorRecord* apAttacker)
{
    if (!m_session.AcceptingInput() || !m_pPort || !m_input->Read() || !DeferPair(aAttack, aSource))
        return false;
    if (ShouldWindUp(aAttack, m_session.Local(), m_local, apAttacker, Find(m_swings, aAttack.attacker.actor)))
        Request(aAttack);
    return true;
}

void KillMoves::Request(const Attack& aAttack)
{
    auto& window = m_swings[aAttack.attacker.actor];
    window = {aAttack, false, m_now};
    if (!m_pPort->WindUp(aAttack))
    {
        window.closed = true;
        return;
    }
    m_session.Send(MessageFrom<RequestPair>(aAttack));
}

void KillMoves::Process(const SelectedSwing& aPick)
{
    const auto view = m_input->Read();
    const auto& attack = aPick.attack;
    const auto* last = Find(m_swings, attack.attacker.actor);
    if (m_pPort && m_session.AcceptingInput() && view && CanRequest(*view, aPick) &&
        (!last || last->attack.attacker != attack.attacker || last->attack.swing < attack.swing))
        Request(attack);
}

void KillMoves::Process(const OrdinaryHit& aHit)
{
    auto* current = Find(m_swings, aHit.attacker.actor);
    if (current && current->attack.attacker == aHit.attacker && current->attack.swing == aHit.swing)
        current->closed = true;
}

std::shared_ptr<const PairView> KillMoves::Snapshot(const PairAction* apStarting) const
{
    auto view = std::make_shared<PairView>();
    view->world = m_session.World();
    view->local = m_local;
    view->accepting = m_pPort && m_session.AcceptingInput();
    for (const auto& [id, run] : m_runs)
    {
        const bool retired = run.pair.phase == PairPhase::Retired;
        const bool ownsGraphs = run.playback == PairPlayback::Playing || run.playback == PairPlayback::Finishing;
        if (retired && !ownsGraphs)
            continue;
        const auto& attack = run.pair.attack;
        const bool mayKill = !retired && !run.releasing && run.pair.starter == m_session.Local();
        PairClaim claim{id, attack.attacker, attack.victim, mayKill, run.instance, ownsGraphs};
        // Only the matching native registrations can present this token during the call.
        if (apStarting && apStarting->pair == id)
        {
            claim.instance = NativeInstance{apStarting->instance, apStarting->actors, apStarting->action, apStarting->idle};
            claim.ownsGraphs = true;
        }
        view->claims.push_back(claim);
    }
    return view;
}

void KillMoves::Publish(const PairAction* apStarting)
{
    m_input->view.Publish(Snapshot(apStarting));
}

void KillMoves::Step(const Pair& aPair, PairPhase aPhase, const PairLayout& aLayout)
{
    const auto& attack = aPair.attack;
    m_session.Send(
        MessageFrom<RequestPairStep>({aPair.id, attack.attacker, attack.victim, attack.swing, aPhase, aLayout}));
}

void KillMoves::Finish(Run& aRun)
{
    if (aRun.playback != PairPlayback::Playing)
        return;
    aRun.playback = PairPlayback::Finishing;
    if (aRun.pair.starter == m_session.Local() && aRun.pair.phase != PairPhase::Retired)
        Step(aRun.pair, PairPhase::Finishing);
}

void KillMoves::Process(const PairEnded& aEnd)
{
    if (auto* run = Find(m_runs, aEnd.pair); run && run->instance == aEnd.instance)
        Finish(*run);
}

void KillMoves::Process(const QueuedKill& aTask)
{
    const auto* run = Find(m_runs, aTask.pair);
    if (run && run->instance && run->pair.starter == m_session.Local() && MatchesTask(run->pair, *run->instance, aTask))
        if (m_jobs.try_emplace(aTask.task, aTask).second)
            ++m_totals.queued;
}

void KillMoves::Process(const CancelKill& aCancel)
{
    if (aCancel.world == m_session.World() && m_jobs.erase(aCancel.task))
        ++m_totals.cancelled;
}

void KillMoves::Process(const KillDelivery& aDelivery)
{
    const auto* task = Find(m_jobs, aDelivery.task);
    if (!task || aDelivery.world != m_session.World() || task->victim != aDelivery.victim)
        return;
    auto* run = Find(m_runs, task->pair);
    if (run && run->instance && !run->blowReported)
        if (auto blow = ResolveBlow(run->pair, *run->instance, *task, aDelivery))
        {
            run->blowReported = true;
            ++m_totals.delivered;
            m_session.Send(MessageFrom<RequestBlow>(*blow));
        }
    m_jobs.erase(aDelivery.task);
}

void KillMoves::Release(Run& aRun)
{
    aRun.releasing = true;
    auto closing = Snapshot();
    {
        // Close admission under the same lock as Queued. A worker that won the race
        // after Drain still owns its delivery or cancellation before we can retire.
        std::lock_guard guard(m_input->lock);
        for (const auto& report : m_input->pending)
            if (const auto* job = std::get_if<QueuedKill>(&report); job && job->pair == aRun.pair.id)
            {
                aRun.releasing = false;
                return;
            }
        m_input->view.Publish(std::move(closing));
    }
    // The victim stays protected until the host releases both roles.
    Step(aRun.pair, PairPhase::Retired);
}

void KillMoves::Update(GameLoop, uint64_t aNow)
{
    // PerformGrantedPair posted its start first, even for callbacks nested inside the call.
    if (!m_input->Read())
        return;
    m_now = aNow;
    for (const auto& callback : m_input->Drain())
        std::visit([this](const auto& aEvent) { Process(aEvent); }, callback);
    for (auto& [id, window] : m_swings)
    {
        if (window.closed)
            continue;
        const auto state = m_pPort->ReadSwing(window.attack);
        window.closed = !KeepSwing(window, state, aNow);
        if (state && state->phase)
            window.started = true;
    }
    // Do not seal the finishing pair until a full native boundary after exit. The same
    // update can still enqueue a kill after PairEnd.
    for (auto& [id, run] : m_runs)
        if (run.playback == PairPlayback::Restored && run.pair.starter == m_session.Local() &&
            !run.releasing && run.pair.phase != PairPhase::Retired &&
            std::ranges::none_of(m_jobs, [id](const auto& aJob) { return aJob.second.pair == id; }))
            Release(run);
}

void KillMoves::Capture(GameLoop, uint64_t aNow, std::span<const ActorSource> aSources, const CopyView& aActors)
{
    if (!m_pPort || !m_session.AcceptingInput() || !m_input->Read())
        return;
    m_pPort->Publish(m_input, aNow, aSources, aActors);
}

void KillMoves::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* life = MessageAs<NotifyPlayerLife>(aNotice))
        m_local = *life;
    else if (const auto* pair = MessageAs<NotifyPair>(aNotice))
    {
        if (pair->phase == PairPhase::Retired)
        {
            Process(OrdinaryHit{pair->attack.attacker, pair->attack.swing});
            if (auto* run = Find(m_runs, pair->id))
            {
                run->pair.phase = PairPhase::Retired;
                run->playback = FollowPair(run->playback, pair->phase);
                std::erase_if(m_jobs, [pair](const auto& aJob) { return aJob.second.pair == pair->id; });
            }
        }
        else
        {
            auto& run = m_runs[pair->id];
            if (run.pair.phase == PairPhase::Retired)
                return;
            run.pair = *pair;
            run.awaitingNotice = false;
            run.playback = FollowPair(run.playback, pair->phase);
        }
    }
    else if (const auto* event = MessageAs<NotifyPairDeath>(aNotice))
    {
        const auto body = event->blow.victim;
        if (m_pPort && m_applied.emplace(body.actor, body.life).second)
        {
            m_deaths.push_back({event->blow.attacker, body});
            if (event->reward == m_session.Local())
                m_awards.push_back(*event);
        }
    }
    else if (const auto* retired = MessageAs<NotifyRetireActor>(aNotice))
    {
        if (const auto* swing = Find(m_swings, retired->actor); swing && swing->attack.attacker == *retired)
            m_swings.erase(retired->actor);
        std::erase_if(m_deaths, [retired](const auto& aEvent) { return aEvent.victim == *retired; });
        std::erase_if(m_awards, [retired](const auto& aEvent) { return aEvent.blow.victim == *retired; });
    }
    else
        return;
    Publish();
}
} // namespace Coop
