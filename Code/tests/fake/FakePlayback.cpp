#include <algorithm>
#include <animation/ReplayTypes.h>
#include <copy/rules/Population.h>
#include <fake/FakePlayback.h>
#include <ranges>
#include <utility>
#include <cmath>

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
    {
        const auto it = earlyClimbs.find(aBody.actor);
        const auto place = positions.contains(aBody.actor) ? positions.at(aBody.actor) : Location{};
        // 37171 builds a controller only in an attached cell, at process level 1 or lower.
        return Controller{*key, place, it != earlyClimbs.end() && it->second == *key,
                          knock.contains(aBody.actor) && knock.at(aBody.actor) != 0,
                          !enteringHigh.contains(aBody.actor) && !unloaded.contains(place.cell), Sit(aBody.actor) != 0};
    }
    return {};
}

bool FakePlayback::PlaceFallen(const FallenActor& aActor, const Location& aPlace)
{
    const auto* source = std::get_if<ActorSource>(&aActor);
    const auto key = source ? Resolve(source->body.actor) : std::optional{std::get<ActorKey>(aActor)};
    if (!key || (source && source->body != key->body) || waitingForRagdoll || !Live(*key))
        return false;
    falls.push_back(*key);
    positions[key->body.actor] = aPlace;
    if (source)
    {
        if (source->handle)
            locations[source->handle] = aPlace;
        else
            player = aPlace;
    }
    return true;
}

void FakePlayback::Place(const ActorKey& aKey, const Location& aPlace, PlaceCall aCall, bool aArrival)
{
    if (!unloaded.contains(aPlace.cell) && Live(aKey))
    {
        if (aArrival)
            landings[aKey.body.actor] = aPlace;
        moves.push_back(TravelStep::Place);
        if (const auto down = knock.find(aKey.body.actor); down != knock.end() && down->second)
            if (const auto at = positions.find(aKey.body.actor); at != positions.end())
                carried[aKey.body.actor] += std::abs(at->second.z - aPlace.z);
        // MoveTo (56626) ends the interaction (38697, 39798), which releases the process's instant set.
        const auto it = positions.find(aKey.body.actor);
        if (it != positions.end() && it->second.cell != aPlace.cell)
            clipFiles[{aKey.body.actor, ClipHolder::Process}].erase(4);
        if (fitClear > 0 && (it == positions.end() || it->second.cell != aPlace.cell))
            enteringHigh[aKey.body.actor] = highDelay;
        // A warp leaves the controller on whatever it stood on. Only its next step finds out (78275).
        const bool grounded = it == positions.end() || it->second.grounded;
        positions[aKey.body.actor] = aPlace;
        positions[aKey.body.actor].grounded = grounded;
        if (aCall == PlaceCall::MoveTo && onMoveTo)
            onMoveTo(aKey.body.actor);
        if (aArrival && onLanding)
            onLanding(aKey);
    }
}

void FakePlayback::SetDriveTargets(std::span<const DriveTarget> aTargets)
{
    targets.clear();
    sliding.clear();
    earlyClimbs.clear();
    for (const auto& target : aTargets)
    {
        const auto& [key, place, kind, advance] = target;
        if (!Live(key))
            continue;
        targets[key.body.actor] = place;
        if (!place.grounded)
        {
            // The step leaves the ground, unless this game's still reaches the horse.
            positions[key.body.actor].grounded = floor.contains(key.body.actor);
            continue;
        }
        if (kind == DriveKind::Slide)
            sliding.insert(key.body.actor);
        moves.push_back(TravelStep::Drive);
        // Actor::Move (37507) gives a capsule its collision back only out of a seat, before it steps.
        const bool seated = Sit(key.body.actor) != 0;
        const bool collided = positions[key.body.actor].collides;
        if (const auto controller = controllerSteps.find(key.body.actor); controller != controllerSteps.end())
        {
            const auto& at = positions.at(key.body.actor);
            controller->second = CopyTranslation(place.x - at.x, place.y - at.y, place.z - at.z, place.yaw, advance);
            if (controller->second == LocalStep{})
                continue;
        }
        const float shown = positions[key.body.actor].z;
        const auto from = std::exchange(positions[key.body.actor], place);
        if (advance)
        {
            const auto move = CopyTranslation(place.x - from.x, place.y - from.y, 0, 0, advance);
            positions[key.body.actor].x = from.x + move.x;
            positions[key.body.actor].y = from.y + move.y;
        }
        positions[key.body.actor].collides = collided || !seated;
        if (seated && collided)
        {
            // Its seated branch places the capsule in the furniture. The contact solver pushes it out at its cap (79188).
            const float push = kThrowSpeed * (frameSeconds > 0.f ? frameSeconds : .021f);
            positions[key.body.actor].x += push;
            throws.push_back(push);
        }
        // A grounded step writes back the controller's own height, or keeps the body's while its feet are placed (43691).
        if (footPlacement.contains(key.body.actor))
            positions[key.body.actor].z = shown;
        else if (const auto stands = floor.find(key.body.actor); stands != floor.end())
            WriteHeight(key.body.actor, positions[key.body.actor], stands->second, &target);
    }
    for (auto& [id, at] : positions)
        if (at.grounded && !outOfView.contains(id) && (floor.contains(id) || footPlacement.contains(id)))
        {
            const auto goal = std::ranges::find(aTargets, id, [](const DriveTarget& t) { return t.key.body.actor; });
            PlaceFeet(at, goal != aTargets.end() && Resolve(id) == goal->key ? &*goal : nullptr, id);
        }
}

void FakePlayback::WriteHeight(SubjectId aActor, Location& aAt, float aHeight, const DriveTarget* apGoal)
{
    aAt.z = aHeight;
    if (!apGoal || !HeldAtWrite(apGoal->kind, !outOfView.contains(aActor)))
        return;
    if (!Ridden(apGoal->kind))
    {
        aAt.z = StandingHeight({aAt.x, aAt.y, aHeight, aHeight, frameSeconds}, apGoal->place);
        return;
    }
    const auto ride = RideHeight(aAt.x, aAt.y, aHeight, apGoal->place, apGoal->kind == DriveKind::StoppedRide);
    aAt.z = ride.height;
    if (ride.earlyClimb)
        earlyClimbs.emplace(aActor, apGoal->key);
}

void FakePlayback::PlaceFeet(Location& aAt, const DriveTarget* apGoal, SubjectId aActor)
{
    seats[aActor] = aAt.z;
    const float from = aAt.z;
    if (const auto feet = footPlacement.find(aActor); feet != footPlacement.end())
        WriteHeight(aActor, aAt, feet->second, apGoal);
    if (apGoal && !Ridden(apGoal->kind))
        aAt.z = StandingHeight({aAt.x, aAt.y, from, aAt.z, frameSeconds}, apGoal->place);
}

std::optional<NativeGraph> FakePlayback::ObserveGraph(WorldId, ActorLife aBody) const
{
    if (const auto key = Resolve(aBody.actor))
        return NativeGraph{*key, project};
    return {};
}

void FakePlayback::RequestPoint(const ActorKey& aActor)
{
    if (recorder && Resolve(aActor.body.actor) == aActor)
        recorder->RequestPoint();
    else if (captured && Resolve(aActor.body.actor) == aActor)
        Emit(aActor, *captured);
}

void FakePlayback::PresentAt(const PlaybackActor& aActor, uint64_t aTick)
{
    auto& skeleton = skeletons[aActor.Key().body.actor];
    skeleton.playback = aTick;
    // PresentAt runs before any submitted job. Without a job this is the frame's only presentation.
    skeleton.listedForPhysics = NeedsRagdollPass(false, skeleton.ragdoll, false);
    skeleton.Present();
}

void FakePlayback::Submit(const PlaybackActor& aActor, std::weak_ptr<GraphJob> aJob)
{
    scheduled = aJob;
    if (deferGraph)
        return;
    if (const auto job = aJob.lock(); job && job->Execute(aActor.Key(), *this) == GraphResult::Applied)
        skeletons[aActor.Key().body.actor].Present();
}

bool FakePlayback::RestoreGraph(const ActorKey& aActor, const GraphPoint& aPoint)
{
    if (!Live(aActor))
        return false;
    graphs[aActor.body.actor] = aPoint;
    WriteSit(aActor, aPoint.variables.sit);
    restores.push_back(aPoint);
    auto& skeleton = skeletons[aActor.body.actor];
    skeleton.poses.Clear();
    skeleton.elapsed = 0;
    return true;
}

std::vector<GraphProp> FakePlayback::Props(const ActorKey& aActor) const
{
    const auto it = props.find(aActor.body.actor);
    return it == props.end() ? std::vector<GraphProp>{} : it->second;
}

void FakePlayback::Unload(const ActorKey& aActor, uint32_t aForm)
{
    std::erase_if(props.at(aActor.body.actor), [aForm](const GraphProp& aProp) { return aProp.form == aForm; });
}

void FakePlayback::Hold(const ActorKey& aActor, GraphProp aProp)
{
    auto& held = props[aActor.body.actor];
    if (std::ranges::find(held, aProp) == held.end())
        held.push_back(aProp);
}

void FakePlayback::FollowBodyEvent(const PlaybackActor& aActor, GraphEvent aEvent)
{
    auto& state = knock[aActor.Key().body.actor];
    if (!NeedsBodyChange(aEvent, state))
        return;
    bodyChanges.push_back(aEvent);
    state = aEvent == GraphEvent::Ragdoll ? 2 : 5;
}

void FakePlayback::PutPackage(SubjectId aActor, uint8_t aType)
{
    const auto mode = local.contains(aActor) ? ActorMode::Local : ActorMode::Copy;
    const auto step = DecideActorStep(ActorJob::ChoosePackage, mode, false, false);
    if (TakesPackage(step, !running.contains(aActor), aType == kDoNothing))
        running[aActor] = aType;
}

void FakePlayback::EndInterrupt(SubjectId aActor)
{
    running.erase(aActor);
    if (const auto it = stored.find(aActor); it != stored.end())
    {
        PutPackage(aActor, it->second);
        crashed |= !running.contains(aActor);
        stored.erase(it);
    }
}

GraphEvent FakePlayback::SendEvent(const ActorKey& aActor, uint16_t aEvent, const GraphVariables& aVariables)
{
    if (!Live(aActor))
        return GraphEvent::Missing;
    operations.push_back(GraphOperation::Event);
    events.emplace_back(aEvent, aVariables);
    if (const auto idle = idles.find(aEvent); idle != idles.end())
    {
        const auto has = [&](ClipHolder aHolder) {
            return std::ranges::contains(clipFiles[{aActor.body.actor, aHolder}] | std::views::values, idle->second);
        };
        if (!has(ClipHolder::Process) && !has(ClipHolder::Copy))
            skippedIdles.push_back(idle->second);
    }
    if (onInput)
        onInput(aActor.body, {GraphOperation::Event, 0, 0, aEvent, aVariables});
    if (const auto link = copies.linked.find(aActor.body.actor); link != copies.linked.end())
        copies.delivered[link->second.form].push_back(aEvent);
    graphs.at(aActor.body.actor).variables = aVariables;
    WriteSit(aActor, aVariables.sit);
    const auto name = eventNames.find(aEvent);
    return name == eventNames.end() ? GraphEvent::Sent : name->second;
}

bool FakePlayback::StepGraph(const ActorKey& aActor, const GraphInput& aStep)
{
    if (!Live(aActor))
        return false;
    operations.push_back(GraphOperation::Update);
    steps.push_back(aStep.step);
    auto& skeleton = skeletons[aActor.body.actor];
    skeleton.elapsed += aStep.step * 1000.f;
    skeleton.listedForPhysics = skeleton.ragdoll; // 63587 normally registers the passes.
    picks = aStep.picks;
    auto& graph = graphs.at(aActor.body.actor);
    graph.variables = aStep.variables;
    WriteSit(aActor, aStep.variables.sit);
    ++graph.next.update;
    graph.tick = aStep.tick;
    if (onInput)
        onInput(aActor.body, aStep);
    return true;
}

bool FakePlayback::Generate(const ActorKey& aActor, uint64_t aTick)
{
    if (!Live(aActor))
        return false;
    operations.push_back(GraphOperation::Generate);
    if (onInput)
        onInput(aActor.body, {GraphOperation::Generate, aTick});
    auto& skeleton = skeletons[aActor.body.actor];
    skeleton.cleared = false;
    skeleton.bone.translation[0] = skeleton.elapsed;
    skeleton.poses.Add(aTick, std::as_bytes(std::span(&skeleton.bone, 1)));
    return true;
}

FakePlayback::Job FakePlayback::TakeJob()
{
    const auto job = jobs.front();
    jobs.pop_front();
    return job;
}

std::optional<uint64_t> FakePlayback::QueueClips(const ActorKey& aActor, const ClipSet& aClip)
{
    const uint64_t token = ++attempts;
    if (!Live(aActor) || refuse)
        return {};
    queued.push_back(aClip.event);
    if (noFiles.contains(aClip.event))
        return 0;
    const Job job{std::make_shared<Reader>(), aClip.event};
    readers.emplace(token, job.reader);
    if (synchronous)
        job.Complete(42);
    else
        jobs.push_back(job);
    if (const auto run = std::exchange(onQueue, {}))
        run();
    return token;
}

void FakePlayback::UpdateFiles()
{
    if (loading)
    {
        inMemory.insert(loading->event);
        loading->Complete(42);
        loading.reset();
    }
    std::erase_if(jobs, [&](const Job& aJob) {
        if (!inMemory.contains(aJob.event))
            return false;
        aJob.Complete(42);
        return true;
    });
    if (!jobs.empty())
        loading = TakeJob();
}

std::optional<uint64_t> FakePlayback::PollClips(uint64_t aRequest)
{
    const auto reader = readers.at(aRequest);
    if (!reader->unlocked.load())
        return {};
    readers.erase(aRequest);
    return reader->set;
}

bool FakePlayback::BindClips(const ActorKey& aActor, const ClipSet& aClip, ClipHolder aHolder, uint64_t)
{
    if (!Live(aActor))
        return false;
    bound.push_back(aClip.event);
    clipFiles[{aActor.body.actor, aHolder}][aClip.slot] = aClip.event;
    return true;
}

void FakePlayback::ReleaseClips(uint64_t aSet)
{
    released.push_back(aSet);
}

void FakePlayback::StopAnimation()
{
    ++drains;
    for (auto& [id, reader] : readers)
        reader->detached = true;
    if (onDrain)
        onDrain();
}

bool FakePlayback::Reap()
{
    std::erase_if(readers, [this](const auto& aRow) {
        const auto& reader = aRow.second;
        if (!reader->detached || !reader->unlocked.load())
            return false;
        released.push_back(reader->set);
        return true;
    });
    return readers.empty();
}
} // namespace Coop::Tests
