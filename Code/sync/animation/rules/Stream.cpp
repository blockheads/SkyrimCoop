#include <algorithm>
#include <animation/rules/Replay.h>
#include <animation/rules/Stream.h>
#include <iterator>

namespace Coop
{
GraphUse DecideGraphUse(const ChannelSeen& aSeen, bool aJob)
{
    if (aSeen.paired)
        return GraphUse::Native;
    if (aSeen.recording)
        return GraphUse::Record;
    // 37905 starts the local transition synchronously, before a writer change can arrive.
    return aSeen.driving || (!aJob && !aSeen.active) ? GraphUse::Native : GraphUse::Replay;
}

GraphUse DecideEventUse(const ChannelSeen& aSeen)
{
    // A replayed graph takes its events from the recording alone.
    return DecideGraphUse(aSeen, false);
}

bool RecordsInput(const ChannelSeen& aSeen)
{
    return aSeen.recording && !aSeen.paired;
}

bool ClipSlot(uint32_t aSlot)
{
    return aSlot == 3 || aSlot == 4 || aSlot == 47;
}

bool HoldsClips(uint32_t aSlot, bool aLocal)
{
    // A copy's clips arrive with its writer's stream.
    return aLocal && ClipSlot(aSlot);
}

bool AssumesMark(bool aTracked, bool aRecording)
{
    // A local pair cannot ask the AI to walk a remote participant into place.
    return aTracked && !aRecording;
}

bool FollowsBodyEvent(GraphEvent aEvent, uint8_t aKnock, bool aDead, bool aKillMove)
{
    return !aDead && !aKillMove && NeedsBodyChange(aEvent, aKnock);
}

WriterStep DecideGraphWriter(const PlayerId* apOld, PlayerId aWriter, PlayerId aHost)
{
    if (GraphWriter(apOld, aHost) == aWriter)
        return WriterStep::Keep;
    return aWriter == aHost ? WriterStep::Return : WriterStep::Assign;
}

PlayerId GraphWriter(const PlayerId* apWriter, PlayerId aOwner)
{
    return apWriter ? *apWriter : aOwner;
}

bool OffersPoint(WorldId aWorld, const ActorKey& aKey, const std::optional<NativeGraph>& aGraph,
                 const StreamPosition* apRefresh, const GraphPoint& aPoint)
{
    return aGraph && CanCapture(aWorld, aKey, aGraph, aPoint.next.stream) && aGraph->project == aPoint.project &&
           AcceptPoint(apRefresh, aPoint);
}

bool AdvancesClock(const StreamPosition* apStream, const ActorLife* apActor, ActorLife aBody)
{
    return apStream && apStream->state == GraphPhase::Playing && apActor && *apActor == aBody;
}

uint64_t KeptRetry(const StreamPosition* apOld, uint64_t aRetryAfter, const GraphPoint& aPoint)
{
    return apOld && apOld->next.stream == aPoint.next.stream ? aRetryAfter : 0;
}

Feed LimitBacklog(Feed aStep, size_t aWaiting, size_t aArriving)
{
    return aStep == Feed::Append && aWaiting + aArriving > 4096 ? Feed::Interrupt : aStep;
}

ScheduledRun ScheduleRun(const GraphRun& aRun, uint64_t aLastTick, const std::deque<TimedInput>& aPending)
{
    // An event waits for its update, even across two batches. Generate belongs to the previous update.
    ScheduledRun result;
    result.inputs.reserve(aRun.inputs.size());
    size_t waiting{};
    for (const auto& input : aRun.inputs)
    {
        auto& queued = result.inputs.emplace_back(TimedInput{input});
        if (input.kind == GraphOperation::Update)
        {
            aLastTick = input.tick;
            if (!result.release)
                result.release = aLastTick;
            for (; waiting < result.inputs.size(); ++waiting)
                if (auto& earlier = result.inputs[waiting]; !earlier.due)
                    earlier.due = aLastTick;
        }
        else if (input.kind == GraphOperation::Generate)
            queued.due = aLastTick;
    }
    if (result.release)
        for (size_t n = aPending.size(); n > 0; --n)
        {
            const auto& earlier = aPending[n - 1];
            if (earlier.input.kind == GraphOperation::Update)
                break;
            if (!earlier.due)
                result.waiting.push_back(n - 1);
        }
    return result;
}

InputStamp StampInput(const GraphInput& aInput, uint64_t aLastTick)
{
    return {aInput.kind == GraphOperation::Update ? aInput.tick : aLastTick,
            aInput.kind == GraphOperation::Generate ? aLastTick : aInput.tick};
}

PlayPlan DecidePlay(const StreamPosition& aPosition, ActorLife aBody, bool aPaired, uint64_t aNow, uint64_t aRetryAfter)
{
    if (aPosition.next.stream.body != aBody || aPosition.state == GraphPhase::Ended || aPaired)
        return {PlayStep::Ignore, aRetryAfter};
    if (aPosition.state != GraphPhase::Interrupted)
        return {PlayStep::Play, aRetryAfter};
    const auto retry = RetryPoint(aNow, aRetryAfter);
    return retry ? PlayPlan{PlayStep::AskAgain, *retry} : PlayPlan{PlayStep::Wait, aRetryAfter};
}

JobStep DecideJob(const ActorKey& aJob, const ActorKey& aActor, GraphResult aResult)
{
    if (aJob != aActor || aResult == GraphResult::Failed)
        return JobStep::Interrupt;
    return aResult == GraphResult::Applied ? JobStep::Finish : JobStep::Wait;
}

ClipStep DecideClips(std::span<const ClipResult> aClips)
{
    const auto it = std::ranges::find_if(aClips, [](auto aResult) { return aResult != ClipResult::Bound; });
    if (it == aClips.end())
        return ClipStep::Ready;
    return *it == ClipResult::Pending ? ClipStep::Wait : ClipStep::Interrupt;
}

PairChange ComparePairs(std::span<const ActorLife> aBefore, std::span<const ActorLife> aNow)
{
    PairChange result;
    std::ranges::copy_if(aNow, std::back_inserter(result.entered),
                         [&](auto aBody) { return std::ranges::find(aBefore, aBody) == aBefore.end(); });
    std::ranges::copy_if(aBefore, std::back_inserter(result.left),
                         [&](auto aBody) { return std::ranges::find(aNow, aBody) == aNow.end(); });
    return result;
}

bool BreaksReplay(const StreamPosition& aPosition, ActorLife aBody)
{
    // Drop jobs on entry and any inputs received during the scene on exit. The two
    // games can leave on different frames, so resume from a fresh owner point.
    return aPosition.next.stream.body == aBody && aPosition.state != GraphPhase::Ended;
}

PointAnswer DecidePointAnswer(const ActorRole& aActor, PlayerId aSender, const StreamPosition* apLast, bool aRefreshing,
                              const GraphPoint& aPoint)
{
    if (!OwnsGraph(aActor, aSender, aPoint.next.stream.body))
        return PointAnswer::Ignore;
    if (AcceptPoint(apLast, aPoint))
        return PointAnswer::Accept;
    // Inputs may advance the host's cursor while a refresh is in flight.
    return apLast && aRefreshing ? PointAnswer::AskAgain : PointAnswer::Ignore;
}

PointSupply DecideSupply(PlayerId aWriter, PlayerId aViewer, const StreamPosition& aPosition, bool aCached,
                         bool aRefreshing)
{
    if (aWriter == aViewer || aPosition.state == GraphPhase::Ended)
        return PointSupply::Nothing;
    if (aCached)
        return PointSupply::Cached;
    return aRefreshing ? PointSupply::Nothing : PointSupply::AskWriter;
}

bool DropsBacklog(size_t aBytes, uint64_t aOperations)
{
    // The main loop can pause while jobs keep running. Keep at most four runs or 2 MiB of payload.
    return aBytes > size_t{2} * 1024 * 1024 || aOperations >= 4096;
}
} // namespace Coop
