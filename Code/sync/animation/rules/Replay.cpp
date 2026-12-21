#include <algorithm>
#include <animation/rules/Replay.h>
#include <animation/rules/Variables.h>
#include <array>
#include <cmath>

namespace Coop
{
namespace
{
constexpr unsigned kUpdatesPerJob = 4;

bool ValidClip(const ClipSet& aClip)
{
    return (aClip.slot == 3 || aClip.slot == 4 || aClip.slot == 47) && !aClip.event.empty() &&
           aClip.event.size() <= 512 && aClip.event.find('\0') == std::string::npos;
}
} // namespace

bool NeedsRagdollPass(bool aUpdated, bool aHasDriver, bool aSuspended)
{
    return !aUpdated && aHasDriver && !aSuspended;
}

bool CanTakePoint(bool aPaired, bool aKillMove, int32_t aWaitingEvents)
{
    // The drain (63583) after the next update hands on waiting events, and the props they bring.
    return !aPaired && !aKillMove && aWaitingEvents == 0;
}

bool NeedsBodyChange(GraphEvent aEvent, uint8_t aKnock)
{
    if (aEvent == GraphEvent::Ragdoll)
        return aKnock == 0;
    return aEvent == GraphEvent::GetUpBegin && aKnock >= 1 && aKnock <= 4;
}

int32_t NodeChoice(const std::vector<NodePick>& aPicks, uint16_t aNode, int32_t aFallback)
{
    for (const auto& pick : aPicks)
        if (pick.node == aNode)
            return pick.value;
    return aFallback;
}

bool OwnsGraph(const ActorRole& aActor, PlayerId aSender, ActorLife aBody)
{
    return aActor.owner == aSender && aActor.body == aBody;
}

std::optional<uint64_t> RetryPoint(uint64_t aNow, uint64_t aRetryAfter)
{
    constexpr uint64_t kRetryMs = 2000;
    if (aNow < aRetryAfter)
        return {};
    return aNow + kRetryMs;
}

std::vector<uint32_t> StaleProps(const std::vector<GraphProp>& aHeld, const std::vector<GraphProp>& aTarget)
{
    std::vector<uint32_t> stale;
    for (const auto& prop : aHeld)
        if (std::ranges::find(aTarget, prop) == aTarget.end())
            stale.push_back(prop.form);
    return stale;
}

bool CanBind(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph)
{
    return aGraph && aGraph->key == aKey && aKey.registration && aKey.graph && aKey.model;
}

ClipHolder HolderOf(const ClipSet& aClip)
{
    // An interaction's end (39798) releases the process's instant set, and moving a copy to another cell ends one.
    // A movement idle (47) has no place in the process.
    return aClip.slot == 3 ? ClipHolder::Process : ClipHolder::Copy;
}

bool CanCapture(WorldId aWorld, const ActorKey& aKey, const std::optional<NativeGraph>& aGraph, GraphStreamId aStream)
{
    return aKey.body.actor != SubjectId{} && aKey.body.life != LifeId{} && aKey.world == aWorld &&
           aKey.body == aStream.body && aKey.registration && aKey.model && aKey.graph && aGraph &&
           aGraph->key == aKey && aGraph->project;
}

bool CanEndGraph(const StreamPosition& aCurrent, GraphStreamId aStream)
{
    return aCurrent.state != GraphPhase::Ended && aCurrent.next.stream == aStream;
}

bool AcceptPoint(const StreamPosition* apPosition, const GraphPoint& aPoint)
{
    const auto& next = aPoint.next;
    if (!next.stream.generation || !aPoint.project || aPoint.state.empty() || aPoint.variables.sit > 15 ||
        next.update > next.operation)
        return false;
    for (const auto& prop : aPoint.props)
        if (!prop.form)
            return false;
    std::array<bool, 48> slots{};
    for (const auto& clip : aPoint.clips)
    {
        if (!ValidClip(clip) || slots[clip.slot])
            return false;
        slots[clip.slot] = true;
    }
    if (!apPosition)
        return true;
    const auto& last = apPosition->next;
    if (next.stream.body != last.stream.body)
        return false;
    if (next.stream.generation != last.stream.generation)
        return next.stream.generation > last.stream.generation;
    return apPosition->state != GraphPhase::Ended && next.operation >= last.operation && next.update >= last.update &&
           aPoint.tick >= apPosition->tick;
}

bool NeedsPoint(const StreamPosition* apCurrent, const GraphPoint& aPoint)
{
    return !apCurrent || apCurrent->state != GraphPhase::Playing || apCurrent->next != aPoint.next ||
           (!apCurrent->tick && aPoint.tick);
}

RunDecision DecideRun(const StreamPosition* apPosition, const GraphRun& aRun)
{
    if (aRun.inputs.empty() || !aRun.first.stream.generation || aRun.first.update > aRun.first.operation)
        return {};
    if (apPosition &&
        (aRun.first.stream != apPosition->next.stream || apPosition->state != GraphPhase::Playing ||
         aRun.first.operation < apPosition->next.operation || aRun.first.update < apPosition->next.update))
        return {};
    const bool gap = !apPosition || aRun.first != apPosition->next;
    StreamPosition after{aRun.first, apPosition ? apPosition->tick : 0,
                         gap ? GraphPhase::Interrupted : GraphPhase::Playing};
    for (const auto& input : aRun.inputs)
    {
        if (input.variables.sit > 15 || !ValidChanges(input) || after.next.operation == UINT64_MAX)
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

bool NeedsArrivalPoint(const std::deque<TimedInput>& aInputs, uint64_t aLatest)
{
    // A city can stream several seconds of updates during a loading screen. A single
    // job cannot drain this queue, and the hidden model has only one second to catch up.
    if (aInputs.empty() || !aInputs.front().due)
        return false;
    const auto first = *aInputs.front().due;
    if (aLatest < first || aLatest - first < 1000)
        return false;
    unsigned updates{};
    for (const auto& entry : aInputs)
        if (entry.input.kind == GraphOperation::Update && ++updates > kUpdatesPerJob)
            return true;
    return false;
}

namespace
{
// An event (a ragdoll or get-up among them) or a clip load is shown in order.
bool OnlySteps(const GraphPoint& aWaiting, const std::deque<TimedInput>& aInputs)
{
    return std::ranges::all_of(aInputs, [&](const TimedInput& aEntry) {
        // A generate carries no variables of its own.
        const auto kind = aEntry.input.kind;
        return kind == GraphOperation::Generate ||
               (kind == GraphOperation::Update && aEntry.input.variables.sit == aWaiting.variables.sit);
    });
}
} // namespace

bool QuietBacklog(const GraphPoint& aWaiting, const std::deque<TimedInput>& aInputs, uint64_t aLatest, bool aPaired)
{
    // The second test scans the whole queue. Most copies fail the first.
    return !aPaired && NeedsArrivalPoint(aInputs, aLatest) && OnlySteps(aWaiting, aInputs);
}

bool ReplacesWaitingIdle(const GraphPoint& aWaiting, const std::deque<TimedInput>& aInputs, uint64_t aLatest,
                         const GraphPoint& aFresh, bool aPaired)
{
    return aFresh.tick > aWaiting.tick && QuietBacklog(aWaiting, aInputs, aLatest, aPaired) &&
           aFresh.project == aWaiting.project && aFresh.clips == aWaiting.clips &&
           aFresh.variables.sit == aWaiting.variables.sit;
}

bool AwaitsFreshPoint(bool aBehind, bool aLoading, const GraphPoint& aPoint)
{
    return aBehind && !aLoading && std::ranges::any_of(aPoint.clips, [](const ClipSet& aClip) {
        return HolderOf(aClip) == ClipHolder::Process;
    });
}

size_t DueInputs(const std::deque<TimedInput>& aInputs, PlaybackFrame aFrame)
{
    size_t count{};
    unsigned updates{};
    for (const auto& [input, due] : aInputs)
    {
        if (!due || !aFrame.Due({*due}) || input.kind == GraphOperation::Load)
            break;
        // One extra operation only for the pose of the last admitted update.
        constexpr size_t kLimit = 64;
        if (count == kLimit)
        {
            if (input.kind == GraphOperation::Generate && aInputs[count - 1].input.kind == GraphOperation::Update)
                ++count;
            break;
        }
        if (updates == kUpdatesPerJob && input.kind != GraphOperation::Generate)
            break;
        if (input.kind == GraphOperation::Update)
            ++updates;
        ++count;
    }
    return count;
}

uint64_t DueThrough(const std::deque<TimedInput>& aInputs, PlaybackFrame aFrame, uint64_t aPlayed)
{
    for (const auto& [input, due] : aInputs)
    {
        if (due && !aFrame.Due({*due}))
            break;
        if (input.kind == GraphOperation::Update)
            aPlayed = input.tick;
    }
    return aPlayed;
}

bool LevelWithPlayback(const std::deque<TimedInput>& aInputs, PlaybackFrame aFrame)
{
    const auto count = DueInputs(aInputs, aFrame);
    if (count == aInputs.size())
        return true;
    const auto& next = aInputs[count].due;
    return !next || !aFrame.Due({*next});
}

ReplayStep DecideReplay(const ActorKey& aKey, const std::optional<NativeGraph>& aNative,
                        const std::optional<ActorKey>& aInstalled, const GraphPoint* apPoint, const TimedInput* apInput,
                        PlaybackFrame aFrame)
{
    if (!aNative || aNative->key != aKey)
        return ReplayStep::Wait;
    if (aInstalled && *aInstalled != aKey)
        return ReplayStep::Refresh;
    if (apPoint)
    {
        if (apPoint->project != aNative->project)
            return ReplayStep::Wait;
        return aFrame.Due({apPoint->tick}) ? ReplayStep::Restore : ReplayStep::Prepare;
    }
    if (!aInstalled || !apInput || !apInput->due || !aFrame.Due({*apInput->due}))
        return ReplayStep::Wait;
    return ReplayStep::Perform;
}
} // namespace Coop
