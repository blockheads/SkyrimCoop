#include <fake/FakePlayback.h>
#include <utility>

namespace Coop::Tests
{
std::optional<ActorKey> FakePlayback::Resolve(SubjectId aId) const
{
    if (const auto it = local.find(aId); it != local.end())
        return it->second;
    if (const auto it = copies.actors.find(aId); it != copies.actors.end())
        return it->second.key;
    return {};
}

bool FakePlayback::Live(const ActorKey& aKey)
{
    if (const auto run = std::exchange(beforeWrite, {}))
        run();
    return Resolve(aKey.body.actor) == aKey;
}

std::optional<Controller> FakePlayback::ObserveController(WorldId, ActorLife aBody) const
{
    if (const auto key = Resolve(aBody.actor))
        return Controller{*key, positions.contains(aBody.actor) ? positions.at(aBody.actor) : Location{}};
    return {};
}

void FakePlayback::Place(const ActorKey& aKey, const Location& aPlace)
{
    if (Live(aKey))
    {
        moves.push_back(TravelStep::Place);
        positions[aKey.body.actor] = aPlace;
    }
}

void FakePlayback::SetDriveTargets(std::span<const Controller> aTargets)
{
    targets.clear();
    for (const auto& [key, place] : aTargets)
    {
        if (!Live(key))
            continue;
        targets[key.body.actor] = place;
        moves.push_back(TravelStep::Drive);
        positions[key.body.actor] = place;
    }
}

std::optional<NativeGraph> FakePlayback::ObserveGraph(WorldId, ActorLife aBody) const
{
    if (const auto key = Resolve(aBody.actor))
        return NativeGraph{*key, project};
    return {};
}

std::optional<GraphPoint> FakePlayback::Capture(const ActorKey& aActor) const
{
    if (recorder && Resolve(aActor.body.actor) == aActor)
        recorder->RequestPoint();
    return Resolve(aActor.body.actor) == aActor ? captured : std::nullopt;
}

void FakePlayback::Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob)
{
    scheduled = aJob;
    if (!deferGraph)
        if (const auto job = aJob.lock())
            (void)job->Execute(aActor.Key(), *this);
}

bool FakePlayback::RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint)
{
    if (!Live(aActor))
        return false;
    graphs[aActor.body.actor] = aPoint;
    restores.push_back(aPoint);
    return true;
}

bool FakePlayback::SendEvent(const ActorKey& aActor, uint16_t aEvent, const GraphVariables& aVariables)
{
    if (!Live(aActor))
        return false;
    operations.push_back(GraphOperation::Event);
    events.emplace_back(aEvent, aVariables);
    graphs.at(aActor.body.actor).variables = aVariables;
    return true;
}

bool FakePlayback::StepGraph(const ActorKey& aActor, float aStep, const GraphVariables& aVariables)
{
    if (!Live(aActor))
        return false;
    operations.push_back(GraphOperation::Update);
    steps.push_back(aStep);
    auto& graph = graphs.at(aActor.body.actor);
    graph.variables = aVariables;
    ++graph.next.update;
    return true;
}

bool FakePlayback::Generate(const ActorKey& aActor)
{
    if (!Live(aActor))
        return false;
    operations.push_back(GraphOperation::Generate);
    return true;
}

void FakePlayback::Job::Complete(uint64_t aSet) const
{
    const std::lock_guard guard(*lock);
    callback->Loaded(aSet);
}

FakePlayback::Job FakePlayback::TakeJob()
{
    const auto job = jobs.front();
    jobs.pop_front();
    return job;
}

bool FakePlayback::QueueClips(const ActorKey& aActor, const ClipSet& aClip, ClipLock& aLock, ClipCallback& aCallback)
{
    if (!Live(aActor) || refuse)
        return false;
    queued.push_back(aClip.event);
    const Job job{&aLock, &aCallback, aClip.event};
    if (synchronous)
        job.Complete(42);
    else
        jobs.push_back(job);
    if (const auto run = std::exchange(onQueue, {}))
        run();
    return true;
}

bool FakePlayback::BindClips(const ActorKey& aActor, const ClipSet& aClip, uint64_t)
{
    if (!Live(aActor))
        return false;
    bound.push_back(aClip.event);
    return true;
}

void FakePlayback::ReleaseClips(uint64_t aSet)
{
    released.push_back(aSet);
}

void FakePlayback::DrainClipReaders()
{
    ++drains;
    if (onDrain)
        onDrain();
    while (!jobs.empty())
        TakeJob().Complete(91);
}
} // namespace Coop::Tests
