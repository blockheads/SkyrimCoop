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

bool KillMoves::Select(GameLoop, const Attack& aAttack, PairSource aSource, const ActorRecord* apAttacker)
{
    if (!m_session.AcceptingInput() || !m_pPort || !DeferPair(aAttack, aSource))
        return false;
    if (!ShouldWindUp(aAttack, m_session.Local(), m_local, apAttacker, Find(m_swings, aAttack.attacker.actor)))
        return true;
    m_swings[aAttack.attacker.actor] = {aAttack};
    m_pPort->WindUp(aAttack);
    m_session.Send(MessageFrom<RequestPair>(aAttack));
    return true;
}

void KillMoves::Hit(ActorLife aAttacker, uint64_t aSwing)
{
    // Keep the swing number. A second selection callback cannot reopen a closed hit.
    auto* current = Find(m_swings, aAttacker.actor);
    if (current && current->attack.attacker == aAttacker && current->attack.swing == aSwing)
        current->closed = true;
}

void KillMoves::Publish()
{
    auto view = std::make_shared<Published>();
    view->local = m_local;
    for (const auto& [id, run] : m_runs)
    {
        if (run.pair.phase == PairPhase::Retired)
            continue;
        view->protectedActors.push_back(run.pair.attack.victim);
        if (run.instance && run.playback == PairPlayback::Playing)
            view->instances.push_back(*run.instance);
        if (run.pair.starter == m_session.Local())
            view->startedHere.insert(id);
    }
    m_published.store(std::move(view));
}

bool KillMoves::Protected(ActorLife aVictim) const
{
    const auto view = m_published.load();
    return view && std::ranges::find(view->protectedActors, aVictim) != view->protectedActors.end();
}

bool KillMoves::Suppress(const Contact& aContact) const
{
    const auto view = m_published.load();
    return view &&
           std::ranges::any_of(view->instances, [&](const auto& aPair) { return SuppressContact(aPair, aContact); });
}

std::optional<ActorLife> KillMoves::Queued(const QueuedKill& aTask)
{
    const auto view = m_published.load();
    if (!view || aTask.instance.actors.victim.world != m_session.World())
        return {};
    m_callbacks.Post(aTask);
    return NativeCredit(aTask, view->local, view->startedHere.contains(aTask.pair));
}

void KillMoves::Delivered(KillDelivery aDelivery)
{
    m_callbacks.Post(aDelivery);
}

void KillMoves::Cancelled(CancelKill aJob)
{
    m_callbacks.Post(aJob);
}

void KillMoves::Ended(PairEnded aEnd)
{
    m_callbacks.Post(aEnd);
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
        m_jobs.try_emplace(aTask.task, aTask);
}

void KillMoves::Process(const CancelKill& aCancel)
{
    if (aCancel.world == m_session.World())
        m_jobs.erase(aCancel.task);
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
            m_session.Send(MessageFrom<RequestBlow>(*blow));
        }
    m_jobs.erase(aDelivery.task);
}

void KillMoves::Update(GameLoop)
{
    // PerformGrantedPair posted its start first, even for callbacks nested inside the call.
    for (const auto& callback : m_callbacks.Drain())
        std::visit([this](const auto& aEvent) { Process(aEvent); }, callback);
    // Do not seal the finishing pair until a full native boundary after exit. The same
    // update can still enqueue a kill after PairEnd.
    for (auto& [id, run] : m_runs)
        if (run.playback == PairPlayback::Restored && run.pair.starter == m_session.Local() &&
            run.pair.phase != PairPhase::Retired &&
            std::ranges::none_of(m_jobs, [id](const auto& aJob) { return aJob.second.pair == id; }))
        {
            Step(run.pair, PairPhase::Retired);
            run.pair.phase = PairPhase::Retired;
        }
}

void KillMoves::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* life = MessageAs<NotifyPlayerLife>(aNotice))
        m_local = *life;
    else if (const auto* pair = MessageAs<NotifyPair>(aNotice))
    {
        if (pair->phase == PairPhase::Retired)
        {
            Hit(pair->attack.attacker, pair->attack.swing);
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
        m_swings.erase(retired->actor);
        std::erase_if(m_deaths, [retired](const auto& aEvent) { return aEvent.victim == *retired; });
    }
    else
        return;
    Publish();
}
} // namespace Coop
