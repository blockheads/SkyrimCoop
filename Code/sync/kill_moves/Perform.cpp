#include <algorithm>
#include <core/Lookup.h>
#include <kill_moves/KillMoves.h>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

namespace Coop
{
namespace
{
struct LayoutSweep final : PairSweep
{
    explicit LayoutSweep(const PairAction& aAction) : action(aAction)
    {
    }
    const PairAction& action;
    [[nodiscard]] bool Clear(const Sweep& aSweep) const override
    {
        return AllowSweep(action, aSweep);
    }
};

} // namespace

void KillMoves::Start(Run& aRun, const PlaybackClock& aClock)
{
    const auto& pair = aRun.pair;
    const auto& attack = pair.attack;
    const bool replay = pair.starter != m_session.Local();
    if (!m_session.AcceptingInput() || (replay ? pair.phase != PairPhase::Playing : pair.phase != PairPhase::Starting))
        return;
    const auto before = m_pPort->Observe(attack);
    const auto frame = aClock.Frame(attack.attacker.actor, pair.starter, {pair.layout.tick});
    const auto step =
        DecideStart(m_session.World(), pair, Find(m_swings, attack.attacker.actor), replay, frame, before);
    if (step == StartStep::Wait)
        return;
    aRun.playback = PairPlayback::Performing;
    if (!replay)
        Process(OrdinaryHit{attack.attacker, attack.swing});
    if (step == StartStep::Perform && before.attacker && before.victim)
    {
        aRun.before = before;
        const auto action = PrepareAction(pair, {before.attacker->key, before.victim->key}, replay,
                                          m_pPort->ReserveInstance());
        Publish(&action);
        if (!replay)
            m_pPort->AllowClipDeath(action.actors.victim, true);
        if (attack.selection.random)
            m_pPort->SetGraphRandom(action.actors.attacker, attack.selection.random);
        const bool returned = m_input->Read() && m_pPort->PerformGrantedPair(action, LayoutSweep(action));
        if (!m_input->Read())
            return;
        const auto after = m_pPort->Observe(attack);
        aRun.instance = ResolvePairStart(action, before, after, returned);
        if (aRun.instance && after.attacker && after.victim)
        {
            aRun.playback = PairPlayback::Playing;
            if (!replay)
                Step(pair, PairPhase::Playing, {after.attacker->place, after.victim->place, after.tick});
            if (attack.victim == m_local)
                m_pPort->RestrictPlayer(*aRun.instance);
            if (PlaysKillCam(!replay, attack.attacker == m_local))
                m_pPort->PlayKillCam(*aRun.instance);
            return;
        }
        aRun.instance = StartedHalf(action, after);
        Restore(aRun, true);
        aRun.instance.reset();
    }
    else
        aRun.playback = PairPlayback::Skipped;
    if (!replay)
        Release(aRun);
}

void KillMoves::Restore(Run& aRun, bool aFailed)
{
    const auto& attack = aRun.pair.attack;
    auto seen = m_pPort->Observe(attack);
    const auto& instance = aRun.instance;
    if (instance)
    {
        // Stopping the lead can also stop the partner. Read both again before a second call.
        if (DecidePairExit(*instance, seen) == PairExit::Lead)
        {
            m_pPort->StopHalf(instance->actors.attacker, instance->id);
            seen = m_pPort->Observe(attack);
        }
        if (DecidePairExit(*instance, seen) == PairExit::Partner)
        {
            m_pPort->StopHalf(instance->actors.victim, instance->id);
            seen = m_pPort->Observe(attack);
        }
    }
    const auto id = instance ? instance->id : InstanceId{};
    const auto& prior = aRun.before;
    if (prior.attacker && CanRestore(*prior.attacker, seen.attacker))
    {
        m_pPort->Restore(*prior.attacker, id, aFailed);
        // Restoring the lead can start another interaction on the partner.
        seen = m_pPort->Observe(attack);
    }
    if (prior.victim && CanRestore(*prior.victim, seen.victim))
        m_pPort->Restore(*prior.victim, id, aFailed);
    aRun.playback = PairPlayback::Restored;
}

void KillMoves::RevokePermission(const Run& aRun)
{
    // The clip's queued kill can still run after controls and camera are back.
    const auto& victim = aRun.before.victim;
    if (victim && aRun.pair.starter == m_session.Local())
        m_pPort->AllowClipDeath(victim->key, victim->clipDeath);
}

bool KillMoves::HasPendingDeath(ActorLife aVictim) const
{
    return std::ranges::any_of(m_deaths, [aVictim](const PendingDeath& aDeath) {
        return aDeath.victim == aVictim && !aDeath.submitted;
    });
}

PairFinish KillMoves::FinishStep(const Run& aRun) const
{
    if (!m_pPort || !aRun.instance || aRun.ended || aRun.pair.starter == m_session.Local())
        return PairFinish::Restore;
    return DecidePairFinish(*aRun.instance, m_pPort->Observe(aRun.pair.attack), aRun.pair.phase == PairPhase::Retired,
                            aRun.blowLanded, HasPendingDeath(aRun.pair.attack.victim));
}

void KillMoves::ApplyDeaths()
{
    for (auto& death : std::exchange(m_deaths, {}))
    {
        const auto seen = m_pPort->Observe({death.attacker, death.victim});
        if (!m_input->Read())
            return;
        const auto step = DecideDeathPlayback(m_session.World(), death.victim, death.submitted, seen.victim);
        if (step == DeathStep::Done)
            continue;
        if (step == DeathStep::Die && seen.victim)
        {
            const auto credit = KillCredit(death.attacker, m_local, seen.victim->player, death.victim == m_local);
            death.submitted = m_pPort->Die(seen.victim->key, credit);
        }
        m_deaths.push_back(death);
    }
    // Keep the confirmed credit while the statistics sink waits for the same dead victim.
    for (const auto& event : std::exchange(m_awards, {}))
    {
        if (!m_input->Read())
            return;
        if (m_pPort->Award(event))
            ++m_totals.awards;
        else
            m_awards.push_back(event);
    }
}

void KillMoves::BetweenFrames(GameLoop aLoop, const PlaybackClock& aClock)
{
    m_paired.clear();
    m_sliding.clear();
    if (m_runs.empty() && m_deaths.empty() && m_awards.empty())
        return RefreshInput(aLoop);
    if (!m_input->Read())
        return;
    for (auto& [id, run] : m_runs)
    {
        if (!m_pPort)
            continue;
        if (run.instance && run.playback == PairPlayback::Playing)
        {
            const auto seen = m_pPort->Observe(run.pair.attack);
            if (!StillPaired(*run.instance, seen))
                Finish(run);
        }
        bool held{};
        if (run.playback == PairPlayback::Finishing)
        {
            auto step = FinishStep(run);
            if (step == PairFinish::Kill)
            {
                ApplyDeaths();
                if (!m_input->Read())
                    return;
                step = FinishStep(run);
            }
            held = step != PairFinish::Restore;
            if (!held)
                Restore(run, false);
        }
        if (run.playback == PairPlayback::Waiting && !run.awaitingNotice && !run.releasing)
            Start(run, aClock);
        if (!m_input->Read())
            return;
        if (run.releasing || run.pair.phase == PairPhase::Retired)
            RevokePermission(run);
        if (run.instance && (run.playback == PairPlayback::Playing || held))
        {
            m_paired.push_back(run.pair.attack.attacker);
            m_paired.push_back(run.pair.attack.victim);
            if (run.pair.starter != m_session.Local())
                m_sliding.push_back(run.pair.attack.attacker);
        }
    }
    std::erase_if(m_runs, [](const auto& aRow) {
        return aRow.second.pair.phase == PairPhase::Retired && aRow.second.playback != PairPlayback::Finishing;
    });
    ApplyDeaths();
    Publish();
}

void KillMoves::Shutdown(GameLoop, bool aReplaced)
{
    // After PrepareForLoad no old actor can be touched, even if its handle still resolves.
    if (!aReplaced && m_pPort && m_input->Read())
    {
        // Keep ordinary damage blocked during reentrant native cleanup, but close kill admission first.
        for (auto& [id, run] : m_runs)
            run.releasing = true;
        Publish();
        for (auto& [id, run] : m_runs)
        {
            if (!m_input->Read())
                break;
            if (run.instance && run.playback != PairPlayback::Restored)
                Restore(run, false);
            RevokePermission(run);
        }
    }
    // A native stop can itself start a load and withdraw the old view.
    const bool abandon = aReplaced || !m_input->Read();
    m_input->Detach();
    if (m_pPort)
        m_pPort->Clear(*m_input, abandon);
}
} // namespace Coop
