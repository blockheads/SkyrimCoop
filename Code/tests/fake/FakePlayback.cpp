#include <algorithm>
#include <animation/ReplayTypes.h>
#include <copy/rules/Noise.h>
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
                          !enteringHigh.contains(aBody.actor) && !unloaded.contains(place.cell)};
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

void FakePlayback::Place(const ActorKey& aKey, const Location& aPlace, bool aArrival)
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
        const bool collided = it == positions.end() || it->second.collides;
        positions[aKey.body.actor] = aPlace;
        positions[aKey.body.actor].collides = collided && aPlace.collides;
        if (const auto under = ground.find(aKey.body.actor); under != ground.end() && aPlace.z < under->second - 1.f)
            sunk[aKey.body.actor] = aPlace.z;
        if (aArrival && onLanding)
            onLanding(aKey);
    }
}

void FakePlayback::SetDriveTargets(std::span<const DriveTarget> aTargets)
{
    targets.clear();
    sliding.clear();
    earlyClimbs.clear();
    // The physics step after a warp into the ground: the contact solver pushes the body out at its cap.
    std::map<SubjectId, float> thrown;
    for (const auto& [id, z] : std::exchange(sunk, {}))
        if (const auto at = positions.find(id); at != positions.end())
        {
            const float rise = kThrowSpeed * (frameSeconds > 0.f ? frameSeconds : .021f);
            at->second.z = z + rise;
            thrown[id] = at->second.z;
            throws.push_back(rise);
        }
    for (const auto& [key, place, hasDriver, slides, shortStep, stoppedRide] : aTargets)
    {
        if (!Live(key))
            continue;
        targets[key.body.actor] = place;
        if (!place.grounded)
            continue;
        if (slides)
            sliding.insert(key.body.actor);
        moves.push_back(TravelStep::Drive);
        // Actor::Move (37507) gives a capsule its collision back only out of a seat, before it steps.
        const bool seated = Sit(key.body.actor) != 0;
        const bool collided = positions[key.body.actor].collides;
        if (const auto controller = controllerSteps.find(key.body.actor); controller != controllerSteps.end())
        {
            const auto& at = positions.at(key.body.actor);
            controller->second = CopyTranslation(place.x - at.x, place.y - at.y, place.z - at.z, place.yaw, shortStep);
            if (controller->second == LocalStep{})
                continue;
        }
        positions[key.body.actor] = place;
        positions[key.body.actor].collides = collided || !seated;
        if (seated && collided)
        {
            // Its seated branch places the capsule in the furniture, and the contact solver throws it out.
            const float push = kThrowSpeed * (frameSeconds > 0.f ? frameSeconds : .021f);
            positions[key.body.actor].x += push;
            throws.push_back(push);
        }
        // The controller writes back its own floor after a grounded step.
        const auto stands = [&] -> std::optional<float> {
            if (const auto it = thrown.find(key.body.actor); it != thrown.end())
                return it->second;
            if (const auto it = floor.find(key.body.actor); it != floor.end())
                return it->second;
            if (const auto it = ground.find(key.body.actor); it != ground.end())
                return std::max(it->second, place.z);
            return {};
        }();
        if (stands)
        {
            const auto step = StepHeight(place.x, place.y, *stands, place, hasDriver, stoppedRide);
            positions[key.body.actor].z = step.height;
            if (step.earlyClimb)
                earlyClimbs.emplace(key.body.actor, key);
        }
    }
    // 43690 can write after placement even when no movement job stepped the horse.
    for (const auto& [id, height] : footPlacement)
    {
        auto& at = positions.at(id);
        const auto goal = std::ranges::find_if(aTargets, [id](const DriveTarget& t) { return t.key.body.actor == id; });
        at.z = goal != aTargets.end() && Resolve(id) == goal->key
                   ? StepHeight(at.x, at.y, height, goal->place, goal->hasDriver, goal->stoppedRide).height
                   : height;
    }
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

    const auto step = DecideActorStep(ActorJob::ChoosePackage, mode, false, false);
    if (TakesPackage(step, !running.contains(aActor), aType == kDoNothing))
        running[aActor] = aType;
}

void FakePlayback::UpdateAI(SubjectId aActor, float aSeconds)
{
    auto& held = noise[aActor];
    const auto mode = local.contains(aActor) ? ActorMode::Local : ActorMode::Copy;
    switch (DecideActorStep(ActorJob::Update, mode, false, false))
    {
    case ActorStep::Native: // 37347 at 0x14067A046
        if (held.timer > 0.f)
            held.timer -= aSeconds;
        else
            held.value = 0;
        break;
    case ActorStep::MaintainCopy:
        held = KeepCopy({}, held, aSeconds).noise;
        break;
    default:
        break;
    }
}

GraphEvent FakePlayback::SendEvent(const ActorKey& aActor, uint16_t aEvent, const GraphVariables& aVariables)
{
    if (!Live(aActor))
        return GraphEvent::Missing;
    if (aEvent == kSwing)
        Swing(aActor.body.actor);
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
