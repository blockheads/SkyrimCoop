#include <animation/rules/Replay.h>
#include <array>
#include <cmath>

namespace Coop
{
namespace
{
bool ValidClip(const ClipSet& aClip)
{
    return aClip.slot < 8 && !aClip.event.empty();
}
} // namespace

bool OwnsGraph(const ActorRole* apActor, PlayerId aSender, ActorLife aBody)
{
    return apActor && apActor->owner == aSender && apActor->body == aBody;
}

bool CanBind(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph)
{
    return aGraph && aGraph->key == aKey && aKey.registration && aKey.graph && aKey.model;
}

bool CanCapture(WorldId aWorld, const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, GraphStreamId aStream)
{
    return aKey.world == aWorld && aKey.body == aStream.body && aKey.registration && aKey.model && aKey.graph &&
           aGraph && aGraph->key == aKey && aGraph->project;
}

bool AcceptPoint(const StreamPosition* apPosition, const GraphPoint& aPoint)
{
    const auto& next = aPoint.next;
    if (!next.stream.generation || !aPoint.project || aPoint.state.empty() || next.update > next.operation)
        return false;
    std::array<bool, 8> slots{};
    for (const auto& clip : aPoint.clips)
    {
        if (!ValidClip(clip) || slots[clip.slot])
            return false;
        slots[clip.slot] = true;
    }
    if (!apPosition)
        return true;
    const auto& last = apPosition->next;
    return next.stream.body == last.stream.body && (next.stream.generation > last.stream.generation ||
                                                    (next.stream == last.stream && next.operation >= last.operation &&
                                                     next.update >= last.update && aPoint.tick >= apPosition->tick));
}

bool NeedsPoint(const StreamPosition* apCurrent, const GraphPoint& aPoint)
{
    return !apCurrent || apCurrent->interrupted || apCurrent->next != aPoint.next;
}

RunDecision DecideRun(const StreamPosition* apPosition, const GraphRun& aRun)
{
    if (aRun.inputs.empty() || !aRun.first.stream.generation || aRun.first.update > aRun.first.operation)
        return {};
    if (apPosition &&
        (aRun.first.stream != apPosition->next.stream || apPosition->interrupted ||
         aRun.first.operation < apPosition->next.operation || aRun.first.update < apPosition->next.update))
        return {};
    const bool gap = !apPosition || aRun.first != apPosition->next;
    StreamPosition after{aRun.first, apPosition ? apPosition->tick : 0, gap};
    for (const auto& input : aRun.inputs)
    {
        if (after.next.operation == UINT64_MAX)
            return {};
        ++after.next.operation;
        switch (input.kind)
        {
        case GraphOperation::Event:
            break;
        case GraphOperation::Load:
            if (!ValidClip(input.clip))
                return {};
            break;
        case GraphOperation::Generate:
            if (!after.next.update)
                return {};
            break;
        case GraphOperation::Update:
            if (input.tick < after.tick || !std::isfinite(input.step) || input.step < 0 ||
                after.next.update == UINT64_MAX)
                return {};
            ++after.next.update;
            after.tick = input.tick;
            break;
        default:
            return {};
        }
    }
    return {gap ? Feed::Interrupt : Feed::Append, after};
}

bool CanDisplayGraph(const Representation* apActor, ActorLife aBody)
{
    return apActor && apActor->record.actor.body == aBody && apActor->ready && apActor->binding &&
           apActor->binding->graph;
}

ReplayStep DecideReplay(const ActorKey& aKey, const std::optional<NativeGraph>& aNative,
                        const std::optional<ActorKey>& aInstalled, const GraphPoint* apPoint, const TimedInput* apInput,
                        uint64_t aTick)
{
    if (!aNative || aNative->key != aKey)
        return ReplayStep::Wait;
    if (aInstalled && *aInstalled != aKey)
        return ReplayStep::Refresh;
    if (apPoint)
    {
        if (apPoint->project != aNative->project || apPoint->tick > aTick)
            return ReplayStep::Wait;
        return ReplayStep::Restore;
    }
    if (!aInstalled || !apInput || !apInput->due || *apInput->due > aTick)
        return ReplayStep::Wait;
    return ReplayStep::Perform;
}
} // namespace Coop
