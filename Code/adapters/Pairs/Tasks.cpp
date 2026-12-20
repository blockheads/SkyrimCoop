#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <ScopedSet.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Pairs/Pairs.h>
#include <algorithm>
#include <utility>

namespace Coop::Native
{
thread_local Pairs::Job* Pairs::s_pending{};
thread_local Pairs::Job* Pairs::s_dispatch{};

namespace
{
thread_local Actor* s_playback{};
thread_local Actor* s_player{};

const MiddleProcess* ProcessOf(const Actor& aVictim)
{
    return aVictim.currentProcess ? aVictim.currentProcess->middleProcess : nullptr;
}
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

void Pairs::NoteBlow(const ActorKey& aVictim, const NativeInstance& aPair)
{
    std::lock_guard guard(m_lock);
    const auto it = m_actors.find(aVictim.body.actor);
    if (it == m_actors.end() || it->second.binding.key != aVictim)
        return;
    if (auto& scene = it->second.scene; scene && scene->pair.instance == aPair)
        scene->struck = true;
}

void Pairs::QueueKill(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate,
                      QueueKillCaller aCaller, Engine::SignatureOf<37316>* apReal)
{
    Job job;
    const auto victim = Identify(apVictim);
    const auto killer = aCaller != QueueKillCaller::Other ? Identify(apKiller) : std::nullopt;
    if (victim && victim->scene && killer && killer->input == victim->input)
    {
        const auto& scene = *victim->scene;
        const auto& pair = scene.pair;
        ClipBlow signal{victim->binding.key, killer->binding.key, pair.instance, {}, scene.activated && !scene.ended};
        if (killer->scene)
            signal.killerPair = killer->scene->pair.instance;
        // 42838 names the pair's other participant on every game, also where the victim may not die by its clip.
        if (aCaller == QueueKillCaller::KillActor && victim->input->Reaches(signal))
            NoteBlow(signal.victim, pair.instance);
        signal.playing = !scene.ended || scene.finishing;
        if (victim->clipDeath && victim->input->Reaches(signal))
        {
            const auto origin = aCaller == QueueKillCaller::KillActor ? Origin::ClipKill : Origin::EndKill;
            job.queued = {{},     pair.pair, pair.instance, signal.killer.body, signal.victim.body,
                          origin, victim->binding.player, victim->binding.copy};
            job.input = victim->input;
            job.handle = victim->binding.handle;
            job.identity = apVictim;
        }
    }
    if (!job.identity && victim && victim->input->Protected(victim->binding.key.body))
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

    // 36911 accepted this kill. Allocate before acquiring the lock used by Skyrim's queue.
    ++m_pendingJobs;
    job->middle = ProcessOf(*job->identity);
    job->queued.task = TaskId{++m_nextTask};
    job->permission = job->input->Queued(job->queued);
    std::map<const void*, Job> pending;
    pending.emplace(apTask, *job);
    {
        std::lock_guard guard(m_taskLock);
        m_jobs.merge(pending);
    }
    apReal(apQueue, apTask);
    // Link transfers to a queue node. Inline dispatch consumes the input directly.
    std::map<const void*, Job>::node_type unused;
    {
        std::lock_guard guard(m_taskLock);
        const auto it = m_jobs.find(apTask);
        if (it == m_jobs.end() || it->second.queued.task != job->queued.task)
            return;
        unused = m_jobs.extract(it);
    }
    // Still on the caller that set the flag through 37319. No node or inline dispatch took it.
    if (unused.mapped().input->Read())
        ReleaseQueued(unused.mapped());
    Cancel(unused.mapped());
    --m_pendingJobs;
}

void Pairs::Link(const BSPackedTask* apInput, const void* apNode)
{
    if (!HasPending())
        return;
    std::lock_guard guard(m_taskLock);
    if (auto job = m_jobs.extract(apInput))
    {
        job.key() = apNode;
        m_jobs.insert(std::move(job));
    }
}

void Pairs::Unlink(const void* apNode, const BSPackedTask* apOutput, bool aDispatch)
{
    if (!HasPending())
        return;
    std::lock_guard guard(m_taskLock);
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
    // 36669 can discard several tasks and immediately reuse the node addresses.
    m_discarded.insert(std::move(job));
    --m_pendingJobs;
}

void Pairs::ReleaseQueued(const Job& aJob)
{
    if (!aJob.middle)
        return;
    const Reference victim(aJob.handle, aJob.identity, aJob.queued.instance.actors.victim.form);
    auto* actor = victim.Get();
    if (!actor || actor->IsDead() || ProcessOf(*actor) != aJob.middle)
        return;
    ENGINE_FUNCTION(setQueued, 37319);
    setQueued(actor, false);
}

void Pairs::ReleasePending(const PairCallbacks& aLeaving)
{
    // Claim one flag under the queue lock. The node itself must still reach Dispatch or Unlink.
    for (;;)
    {
        Job owned;
        {
            std::lock_guard guard(m_taskLock);
            const auto it = std::ranges::find_if(m_jobs, [&](const auto& row) {
                return row.second.input.get() == &aLeaving && row.second.middle;
            });
            if (it == m_jobs.end())
                return;
            owned = it->second;
            it->second.middle = nullptr;
        }
        ReleaseQueued(owned);
    }
}

void Pairs::DrainDiscarded(const PairCallbacks* apLeaving)
{
    std::multimap<const void*, Job> dropped;
    {
        std::lock_guard guard(m_taskLock);
        dropped.swap(m_discarded);
    }
    for (const auto& [address, job] : dropped)
    {
        if (job.input.get() == apLeaving || job.input->Read())
            ReleaseQueued(job);
        Cancel(job);
    }
}

void Pairs::Cancel(const Job& aJob) const
{
    if (aJob.permission.allowed)
        aJob.input->Cancelled({aJob.queued.instance.actors.victim.world, aJob.queued.task});
}

bool Pairs::HasPending() const
{
    return m_pendingJobs.load() != 0;
}

void Pairs::Dispatch(const BSPackedTask* apTask, Engine::SignatureOf<36991>* apReal)
{
    std::map<const void*, Job>::node_type found;
    if (HasPending())
    {
        std::lock_guard guard(m_taskLock);
        found = m_jobs.extract(apTask);
    }
    auto* job = found ? &found.mapped() : nullptr;
    // A nested ordinary dispatch must not inherit the outer dispatch's authorization.
    const ScopedSet scope(s_dispatch, job);
    if (!job)
        return apReal(apTask);
    const auto& key = job->queued.instance.actors.victim;
    if (job->input->Read())
    {
        const auto current = Read(key);
        if (apTask->handle == job->handle && current && current->input == job->input &&
            current->binding.handle == job->handle && current->identity == job->identity)
        {
            const Reference victim(job->handle, job->identity, key.form);
            if (const auto* actor = victim.Get(); actor && ProcessOf(*actor) == job->middle)
                apReal(apTask);
        }
        else
            ReleaseQueued(*job);
    }
    if (!job->delivered)
        Cancel(*job);
    --m_pendingJobs;
}

void Pairs::Kill(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate, KillCaller aCaller,
                 Engine::SignatureOf<37896>* apReal)
{
    // The player override records credit before calling the base implementation. Count that chain once.
    if (aCaller == KillCaller::Player && apVictim == s_player)
        return apReal(apVictim, apKiller, aDamage, aFlag, aImmediate);
    // Consume the scoped task once. The outer Dispatch restores the previous scope.
    auto* job = aCaller == KillCaller::Task ? s_dispatch : nullptr;
    if (job)
        s_dispatch = nullptr;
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
    if (!job->permission.allowed || !job->input->Permitted(job->queued) || !row || row->input != job->input ||
        !row->clipDeath || !row->scene || row->scene->pair.instance != job->queued.instance ||
        apVictim != job->identity || apVictim != row->identity || row->binding.handle != job->handle ||
        apVictim->IsDead())
        return;

    // Resolve the nullable native killer independently of the original killer recorded in QueuedKill.
    const auto credited = job->permission.credit == actors.attacker.body ? Read(actors.attacker) : std::nullopt;
    const auto killer =
        credited ? Reference(credited->binding.handle, credited->identity, actors.attacker.form) : Reference{};
    ReleaseHold(*row, *apVictim);
    const auto current = Read(actors.victim);
    if (!current || current->input != job->input || current->identity != apVictim || !current->scene ||
        current->scene->pair.instance != job->queued.instance || !current->clipDeath ||
        !job->input->Permitted(job->queued) || apVictim->IsDead())
        return;
    const ScopedSet player(s_player, apVictim);
    apReal(apVictim, killer.Get(), aDamage, aFlag, aImmediate);

    const auto after = Read(actors.victim);
    if (after && after->input == job->input && after->identity == apVictim && apVictim->IsDead() &&
        apVictim->parentCell)
    {
        job->delivered = true;
        job->input->Delivered(
            {actors.victim.world, job->queued.task, actors.victim.body, true, false, Position(*apVictim), Tick()});
    }
}

bool Pairs::Die(const ActorKey& aVictim, std::optional<ActorLife> aCredit)
{
    const auto row = Read(aVictim);
    if (!row)
        return false;
    const Reference ref(row->binding.handle, row->identity, aVictim.form);
    auto* actor = ref.Get();
    if (!Current(*row, actor) || actor->IsDead())
        return false;
    const auto killer = aCredit ? Read(*aCredit) : std::nullopt;
    const auto source = killer && killer->binding.key.world == aVictim.world
                            ? Reference(killer->binding.handle, killer->identity, killer->binding.key.form)
                            : Reference{};
    ReleaseHold(*row, *actor);
    if (!Current(*row, actor) || !row->input->Read() || actor->IsDead())
        return false;
    const ScopedSet playback(s_playback, actor);
    actor->KillImpl(source.Get(), 100.f, true, false);
    return true;
}

bool Pairs::Award(const Fatality& aDeath)
{
    // 37896 received a null killer locally. Replay only the player's statistics sink,
    // never the death event, quest, loot or perk side effects of another KillImpl.
    const auto row = Read(aDeath.blow.victim);
    auto* player = PlayerCharacter::Get();
    if (!row || !player)
        return false;
    const Reference ref(row->binding.handle, row->identity, row->binding.key.form);
    auto* victim = ref.Get();
    if (!victim || !victim->IsDead() || !row->input->Read())
        return false;
    POINTER_SKYRIMSE(ActorKillStats, stats, 381142);
    ENGINE_FUNCTION(source, 38338);
    ENGINE_FUNCTION(record, 37011);
    const ActorKillCredit event{player, victim};
    record(stats.Get(), &event, source());
    return true;
}
} // namespace Coop::Native
