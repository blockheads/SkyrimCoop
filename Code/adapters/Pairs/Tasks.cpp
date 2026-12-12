#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Pairs/Pairs.h>
#include <utility>

namespace Coop::Native
{
thread_local Pairs::Job* Pairs::s_pending{};
thread_local Pairs::Job* Pairs::s_dispatch{};

namespace
{
thread_local Actor* s_playback{};
thread_local Actor* s_player{};
} // namespace

void Pairs::ReleaseHold(const Entry& aEntry, Actor& aActor)
{
    // Only for the authorized KillImpl. 40036 otherwise queues counted kills for the local player.
    auto* middle = aActor.currentProcess ? aActor.currentProcess->middleProcess : nullptr;
    if (!middle || !middle->deferredKill)
        return;
    if (aEntry.binding.copy && middle->inDeferredKill)
    {
        middle->deferredKill = 1;
        aActor.EndDeferredKill();
    }
    else if (aEntry.recovery && !aEntry.recovery->held && aActor.IsInKillMove() && !middle->inDeferredKill &&
             middle->deferredKill == 1)
    {
        // Inline 38614 dispatch or confirmed playback can precede the clip's own release.
        ENGINE_FUNCTION(release, 38618);
        release(&aActor, false);
    }
}

void Pairs::QueueKill(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate,
                      QueueKillCaller aCaller, Engine::SignatureOf<37316>* apReal)
{
    Job job;
    const auto victim = Identify(apVictim);
    if (victim && victim->clipDeath && victim->scene && (!victim->scene->ended || victim->scene->finishing) &&
        aCaller != QueueKillCaller::Other)
    {
        const auto& pair = victim->scene->pair;
        const auto& actors = pair.instance.actors;
        const auto killer = Identify(apKiller);
        if (killer && killer->scene && killer->scene->pair.instance == pair.instance &&
            actors.attacker == killer->binding.key && actors.victim == victim->binding.key)
        {
            const auto origin = aCaller == QueueKillCaller::KillActor ? Origin::ClipKill : Origin::EndKill;
            job.queued = {{}, pair.pair, pair.instance, actors.attacker.body, actors.victim.body, origin,
                          victim->binding.player};
            job.handle = victim->binding.handle;
            job.identity = apVictim;
        }
    }
    if (!job.identity && victim && m_events.protect(victim->binding.key.body))
        return;
    // Both duplicate checks are inside Skyrim. Neither the call nor the queued bit proves acceptance.
    const ScopedSet pending(s_pending, job.identity ? &job : nullptr);
    apReal(apVictim, apKiller, aDamage, aFlag, aImmediate);
}

void Pairs::Push(TaskQueueInterface* apQueue, const BSPackedTask* apTask, Engine::SignatureOf<36993>* apReal)
{
    auto* job = s_pending;
    if (!job || apTask->type != BSPackedTask::kKill || job->handle != apTask->handle || job->queued.task != TaskId{})
        return apReal(apQueue, apTask);

    // 36911 reached Push. Even if the pool refuses it, 36993 must dispatch this buffer inline.
    {
        std::lock_guard guard(m_lock);
        job->queued.task = TaskId{++m_nextTask};
    }
    job->credit = m_events.queued(job->queued);
    {
        std::lock_guard guard(m_lock);
        m_jobs.emplace(apTask, *job);
    }
    apReal(apQueue, apTask);
    // Either Link or inline Dispatch consumed the input. Never infer completion from a later death.
    {
        std::lock_guard guard(m_lock);
        const auto it = m_jobs.find(apTask);
        if (it == m_jobs.end() || it->second.queued.task != job->queued.task)
            return;
        job->cancelled = it->second.cancelled;
        m_jobs.erase(it);
    }
    Cancel(*job);
}

void Pairs::Link(const BSPackedTask* apInput, const void* apNode)
{
    // 36772 is still under the queue's spin lock. No changes to the engine's task payload.
    std::lock_guard guard(m_lock);
    if (auto job = m_jobs.extract(apInput))
    {
        job.key() = apNode;
        m_jobs.insert(std::move(job));
    }
}

void Pairs::Unlink(const void* apNode, const BSPackedTask* apOutput, bool aDispatch)
{
    std::optional<Job> dropped;
    {
        std::lock_guard guard(m_lock);
        auto job = m_jobs.extract(apNode);
        if (!job)
            return;
        if (aDispatch && apOutput->handle == job.mapped().handle)
        {
            // 36890 and 36891 invoke the handler on this same output buffer after unlocking.
            job.key() = apOutput;
            m_jobs.insert(std::move(job));
            return;
        }
        dropped = job.mapped();
    }
    Cancel(*dropped);
}

void Pairs::Cancel(const Job& aJob) const
{
    if (!aJob.cancelled)
        m_events.cancelled({aJob.queued.instance.actors.victim.world, aJob.queued.task});
}

bool Pairs::HasPending() const
{
    std::lock_guard guard(m_lock);
    return m_dispatching || !m_jobs.empty();
}

void Pairs::Dispatch(const BSPackedTask* apTask, Engine::SignatureOf<36991>* apReal)
{
    std::optional<Job> job;
    {
        std::lock_guard guard(m_lock);
        if (auto found = m_jobs.extract(apTask))
        {
            job = found.mapped();
            ++m_dispatching;
        }
    }
    // A nested ordinary dispatch must not inherit the outer dispatch's authorization.
    const ScopedSet scope(s_dispatch, job ? &*job : nullptr);
    if (!job)
        return apReal(apTask);
    const auto& key = job->queued.instance.actors.victim;
    const auto current = Read(key.body);
    if (!job->cancelled && apTask->handle == job->handle && current && current->binding.key.world == key.world &&
        current->binding.handle == job->handle && current->identity == job->identity)
        apReal(apTask);
    if (!job->delivered)
        Cancel(*job);
    std::lock_guard guard(m_lock);
    --m_dispatching;
}

void Pairs::Kill(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate, KillCaller aCaller,
                 Engine::SignatureOf<37896>* apReal)
{
    // The player override records credit before calling the base implementation. Count that chain once.
    if (aCaller == KillCaller::Player && apVictim == s_player)
        return apReal(apVictim, apKiller, aDamage, aFlag, aImmediate);
    auto* job = aCaller == KillCaller::Task ? std::exchange(s_dispatch, nullptr) : nullptr;
    if (!job)
    {
        if (aCaller == KillCaller::Other && s_playback == apVictim)
            s_playback = nullptr;
        else if (Protected(apVictim))
            return;
        const ScopedSet player(s_player, apVictim);
        return apReal(apVictim, apKiller, aDamage, aFlag, aImmediate);
    }

    const auto& actors = job->queued.instance.actors;
    const auto row = Read(actors.victim);
    if (!row || !row->clipDeath || !row->scene || row->scene->pair.instance != job->queued.instance ||
        apVictim != job->identity || apVictim != row->identity || row->binding.handle != job->handle ||
        apVictim->IsDead())
        return;

    // Resolve the nullable native killer independently of the original killer recorded in QueuedKill.
    const auto credited = job->credit == actors.attacker.body ? Read(actors.attacker) : std::nullopt;
    const auto killer = credited ? Reference(credited->binding.handle, credited->identity, actors.attacker.form)
                                 : Reference{};
    ReleaseHold(*row, *apVictim);
    const ScopedSet player(s_player, apVictim);
    apReal(apVictim, killer.Get(), aDamage, aFlag, aImmediate);

    const auto after = Read(actors.victim);
    if (after && after->identity == apVictim && apVictim->IsDead() && apVictim->parentCell)
    {
        job->delivered = true;
        m_events.delivered({actors.victim.world, job->queued.task, actors.victim.body, true, false, Position(*apVictim),
                            Tick()});
    }
}

void Pairs::Die(const ActorKey& aVictim)
{
    const auto row = Read(aVictim);
    if (!row)
        return;
    const Reference ref(row->binding.handle, row->identity, aVictim.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor) || actor->IsDead())
        return;
    const auto credit = m_events.credit(aVictim);
    const auto killer = credit ? Read(*credit) : std::nullopt;
    const auto source = killer && killer->binding.key.world == aVictim.world
                            ? Reference(killer->binding.handle, killer->identity, killer->binding.key.form)
                            : Reference{};
    ReleaseHold(*row, *actor);
    const ScopedSet playback(s_playback, actor);
    actor->KillImpl(source.Get(), 100.f, true, false);
}

void Pairs::Award(const Fatality& aDeath)
{
    m_events.award(aDeath);
}
} // namespace Coop::Native
