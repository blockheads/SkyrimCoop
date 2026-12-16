#include <animation/rules/ClipHold.h>
#include <animation/rules/PoseTime.h>
#include <animation/rules/Stream.h>
#include <catch2/catch.hpp>
using namespace Coop;

namespace
{
constexpr PlayerId kHost{1}, kBen{2}, kCy{3};
constexpr WorldId kWorld{4};
constexpr ActorLife kHorse{SubjectId{20}, LifeId{2}}, kNext{SubjectId{20}, LifeId{3}}, kOther{SubjectId{21}, LifeId{1}};
constexpr ActorKey kKey{kWorld, kHorse, 0x14, 5, 6, 7};
constexpr GraphStreamId kStream{kHorse, 7};

GraphPoint Point(uint64_t aOperation = 4, uint64_t aTick = 100)
{
    GraphPoint point;
    point.next = {kStream, aOperation, 2};
    point.tick = aTick;
    point.project = 11;
    point.state = "x";
    return point;
}

GraphInput Input(GraphOperation aKind, uint64_t aTick = 0)
{
    GraphInput input;
    input.kind = aKind;
    input.tick = aTick;
    return input;
}
} // namespace

TEST_CASE("A worker records what this game writes and replays the rest, outside a pair", "[animation][copy-graph]")
{
    CHECK(DecideGraphUse({.recording = true}, false) == GraphUse::Record);
    CHECK(DecideGraphUse({.paired = true, .recording = true}, false) == GraphUse::Native);
    CHECK(DecideGraphUse({.paired = true, .active = true}, true) == GraphUse::Native);
    CHECK(DecideGraphUse({}, false) == GraphUse::Native);
    CHECK(DecideGraphUse({}, true) == GraphUse::Replay);
    CHECK(DecideGraphUse({.active = true}, false) == GraphUse::Replay);
    CHECK(DecideGraphUse({.driving = true, .active = true}, true) == GraphUse::Native);

    CHECK(DecideEventUse({.recording = true}) == GraphUse::Record);
    CHECK(DecideEventUse({.active = true}) == GraphUse::Replay);
    CHECK(DecideEventUse({.driving = true, .active = true}) == GraphUse::Native);
    CHECK(DecideEventUse({.paired = true, .active = true}) == GraphUse::Native);
    CHECK(DecideEventUse({}) == GraphUse::Native);
    CHECK(RecordsInput({.recording = true}));
    CHECK_FALSE(RecordsInput({.paired = true, .recording = true}));
    CHECK_FALSE(RecordsInput({.active = true}));
}

TEST_CASE("Clips, marks and body events follow the game that writes the graph", "[animation][copy-graph]")
{
    for (const uint32_t slot : {3u, 4u, 47u})
    {
        CHECK(HoldsClips(slot, true));
        CHECK_FALSE(HoldsClips(slot, false));
    }
    CHECK_FALSE(HoldsClips(5, true));
    CHECK(AssumesMark(true, false));
    CHECK_FALSE(AssumesMark(true, true));
    CHECK_FALSE(AssumesMark(false, false));
    CHECK(CanTakePoint(false, false, false));
    CHECK_FALSE(CanTakePoint(true, false, false));
    CHECK_FALSE(CanTakePoint(false, true, false));
    CHECK_FALSE(CanTakePoint(false, false, true));
    CHECK(FollowsBodyEvent(GraphEvent::Ragdoll, 0, false, false));
    CHECK_FALSE(FollowsBodyEvent(GraphEvent::Ragdoll, 0, true, false));
    CHECK_FALSE(FollowsBodyEvent(GraphEvent::Ragdoll, 0, false, true));
    CHECK_FALSE(FollowsBodyEvent(GraphEvent::Ragdoll, 2, false, false));
}

TEST_CASE("A graph keeps its stream until another player writes it", "[animation][mounts]")
{
    CHECK(DecideGraphWriter(nullptr, kHost, kHost) == WriterStep::Keep);
    CHECK(DecideGraphWriter(&kBen, kBen, kHost) == WriterStep::Keep);
    CHECK(DecideGraphWriter(nullptr, kBen, kHost) == WriterStep::Assign);
    CHECK(DecideGraphWriter(&kBen, kCy, kHost) == WriterStep::Assign);
    CHECK(DecideGraphWriter(&kBen, kHost, kHost) == WriterStep::Return);
    CHECK(GraphWriter(&kBen, kCy) == kBen);
    CHECK(GraphWriter(nullptr, kCy) == kCy);
}

TEST_CASE("A point is offered only from the graph that produced it", "[animation][copy-graph]")
{
    const NativeGraph graph{kKey, 11};
    CHECK(OffersPoint(kWorld, kKey, graph, nullptr, Point()));
    CHECK_FALSE(OffersPoint(kWorld, kKey, NativeGraph{kKey, 12}, nullptr, Point()));
    CHECK_FALSE(OffersPoint(kWorld, kKey, {}, nullptr, Point()));
    CHECK_FALSE(OffersPoint(WorldId{9}, kKey, graph, nullptr, Point()));
    const StreamPosition required{{kStream, 5, 2}, 100};
    CHECK_FALSE(OffersPoint(kWorld, kKey, graph, &required, Point()));
    CHECK(OffersPoint(kWorld, kKey, graph, &required, Point(5)));

    StreamPosition playing{{kStream}, 100};
    CHECK(AdvancesClock(&playing, &kHorse, kHorse));
    CHECK_FALSE(AdvancesClock(&playing, &kNext, kHorse));
    CHECK_FALSE(AdvancesClock(&playing, nullptr, kHorse));
    CHECK_FALSE(AdvancesClock(nullptr, &kHorse, kHorse));
    playing.state = GraphPhase::Interrupted;
    CHECK_FALSE(AdvancesClock(&playing, &kHorse, kHorse));
    CHECK(KeptRetry(&playing, 900, Point()) == 900);
    playing.next.stream.generation = 6;
    CHECK(KeptRetry(&playing, 900, Point()) == 0);
    CHECK(KeptRetry(nullptr, 900, Point()) == 0);
}

TEST_CASE("Events wait for their update across batches and a pose belongs to the last one", "[animation][copy-clock]")
{
    GraphRun run{{kStream},
                 {Input(GraphOperation::Generate), Input(GraphOperation::Event), Input(GraphOperation::Update, 120),
                  Input(GraphOperation::Generate), Input(GraphOperation::Event), Input(GraphOperation::Load),
                  Input(GraphOperation::Update, 140), Input(GraphOperation::Event)}};
    const std::deque<TimedInput> pending{{Input(GraphOperation::Update, 100), 100},
                                         {Input(GraphOperation::Event), {}},
                                         {Input(GraphOperation::Generate), 100},
                                         {Input(GraphOperation::Load), {}}};
    const auto plan = ScheduleRun(run, 100, pending);
    REQUIRE(plan.inputs.size() == 8);
    CHECK(plan.release == 120);
    CHECK(plan.waiting == std::vector<size_t>{3, 1});
    const std::vector<std::optional<uint64_t>> due{100, 120, 120, 120, 140, 140, 140, {}};
    for (size_t i = 0; i < due.size(); ++i)
        CHECK(plan.inputs[i].due == due[i]);
    run.inputs = {Input(GraphOperation::Event)};
    const auto waiting = ScheduleRun(run, 140, pending);
    CHECK_FALSE(waiting.release);
    CHECK(waiting.waiting.empty());
    CHECK_FALSE(waiting.inputs.front().due);

    CHECK(LimitBacklog(Feed::Append, 4000, 96) == Feed::Append);
    CHECK(LimitBacklog(Feed::Append, 4000, 97) == Feed::Interrupt);
    CHECK(LimitBacklog(Feed::Reject, 4000, 97) == Feed::Reject);
    CHECK(LimitBacklog(Feed::Interrupt, 0, 1) == Feed::Interrupt);
    CHECK_FALSE(DropsBacklog(size_t{2} * 1024 * 1024, 4095));
    CHECK(DropsBacklog(size_t{2} * 1024 * 1024 + 1, 0));
    CHECK(DropsBacklog(0, 4096));
}

TEST_CASE("A generated pose inherits its update tick while events keep their own stamp", "[animation][copy-clock]")
{
    const auto update = StampInput(Input(GraphOperation::Update, 140), 100);
    CHECK(update.update == 140);
    CHECK(update.input == 140);
    const auto event = StampInput(Input(GraphOperation::Event, 3), update.update);
    CHECK(event.update == 140);
    CHECK(event.input == 3);
    const auto generate = StampInput(Input(GraphOperation::Generate), event.update);
    CHECK(generate.update == 140);
    CHECK(generate.input == 140);
}

TEST_CASE("An interrupted replay asks again at intervals and a pair leaves the graph alone", "[animation][copy-graph]")
{
    StreamPosition at{{kStream}, 100};
    CHECK(DecidePlay(at, kHorse, false, 500, 0).step == PlayStep::Play);
    CHECK(DecidePlay(at, kHorse, true, 500, 0).step == PlayStep::Ignore);
    CHECK(DecidePlay(at, kNext, false, 500, 0).step == PlayStep::Ignore);
    at.state = GraphPhase::Interrupted;
    const auto ask = DecidePlay(at, kHorse, false, 500, 0);
    CHECK(ask.step == PlayStep::AskAgain);
    CHECK(ask.retryAfter == 2500);
    const auto wait = DecidePlay(at, kHorse, false, 600, ask.retryAfter);
    CHECK(wait.step == PlayStep::Wait);
    CHECK(wait.retryAfter == 2500);
    CHECK(DecidePlay(at, kHorse, true, 3000, 0).step == PlayStep::Ignore);
    CHECK(BreaksReplay(at, kHorse));
    CHECK_FALSE(BreaksReplay(at, kNext));
    at.state = GraphPhase::Ended;
    CHECK(DecidePlay(at, kHorse, false, 500, 0).step == PlayStep::Ignore);
    CHECK_FALSE(BreaksReplay(at, kHorse));

    const std::vector<ActorLife> before{kHorse, kOther}, now{kOther, kNext};
    const auto change = ComparePairs(before, now);
    CHECK(change.entered == std::vector{kNext});
    CHECK(change.left == std::vector{kHorse});
    CHECK(ComparePairs(now, now).entered.empty());
}

TEST_CASE("A failed job or clip interrupts the replay and an unfinished one holds it", "[animation][copy-graph]")
{
    auto rebuilt = kKey;
    ++rebuilt.graph;
    CHECK(DecideJob(kKey, kKey, GraphResult::Applied) == JobStep::Finish);
    CHECK(DecideJob(kKey, kKey, GraphResult::Running) == JobStep::Wait);
    CHECK(DecideJob(kKey, kKey, GraphResult::Waiting) == JobStep::Wait);
    CHECK(DecideJob(kKey, kKey, GraphResult::Failed) == JobStep::Interrupt);
    CHECK(DecideJob(kKey, rebuilt, GraphResult::Applied) == JobStep::Interrupt);

    using enum ClipResult;
    const auto clips = [](std::vector<ClipResult> aResults) { return DecideClips(aResults); };
    CHECK(clips({}) == ClipStep::Ready);
    CHECK(clips({Bound, Bound}) == ClipStep::Ready);
    CHECK(clips({Bound, Pending}) == ClipStep::Wait);
    CHECK(clips({Bound, Failed, Pending}) == ClipStep::Interrupt);
    CHECK(clips({Superseded}) == ClipStep::Interrupt);
}

TEST_CASE("The host keeps asking for a point only while one is owed", "[animation][copy-graph][join]")
{
    const ActorRole actor{kHorse, kBen};
    const StreamPosition ahead{{kStream, 9, 2}, 100}, at{{kStream, 4, 2}, 100};
    CHECK(DecidePointAnswer(actor, kBen, &at, false, Point()) == PointAnswer::Accept);
    CHECK(DecidePointAnswer(actor, kCy, &at, true, Point()) == PointAnswer::Ignore);
    CHECK(DecidePointAnswer(actor, kBen, &ahead, true, Point()) == PointAnswer::AskAgain);
    CHECK(DecidePointAnswer(actor, kBen, &ahead, false, Point()) == PointAnswer::Ignore);
    CHECK(DecidePointAnswer(actor, kBen, nullptr, false, Point()) == PointAnswer::Accept);

    auto ended = at;
    ended.state = GraphPhase::Ended;
    CHECK(DecideSupply(kBen, kCy, at, true, false) == PointSupply::Cached);
    CHECK(DecideSupply(kBen, kCy, at, false, false) == PointSupply::AskWriter);
    CHECK(DecideSupply(kBen, kCy, at, false, true) == PointSupply::Nothing);
    CHECK(DecideSupply(kBen, kBen, at, true, false) == PointSupply::Nothing);
    CHECK(DecideSupply(kBen, kCy, ended, true, false) == PointSupply::Nothing);
}

TEST_CASE("The shown pose trails the writer by one and a half frames", "[animation][copy-clock]")
{
    CHECK(JoinPose({}, 5) == PoseJoin::Append);
    CHECK(JoinPose(10, 11) == PoseJoin::Append);
    CHECK(JoinPose(10, 10) == PoseJoin::Replace);
    CHECK(JoinPose(10, 9) == PoseJoin::Restart);
    CHECK(NextSpacing(20, 100, 140) == Approx(21));
    CHECK(NextSpacing(20, 100, 9000) == Approx(24)); // A pause counts as a tenth of a second.

    const std::vector<uint64_t> ticks{140, 120, 100};
    CHECK_FALSE(PickPose(std::span(ticks).first(1), 20, 140));
    const auto middle = PickPose(ticks, 20, 160); // Shows 130.
    REQUIRE(middle);
    CHECK(middle->age == 1);
    REQUIRE(middle->blend);
    CHECK(*middle->blend == Approx(0.5));
    const auto newest = PickPose(ticks, 20, 170);
    REQUIRE(newest);
    CHECK(newest->age == 0);
    CHECK_FALSE(newest->blend);
    const auto oldest = PickPose(ticks, 20, 100);
    REQUIRE(oldest);
    CHECK(oldest->age == 2);
    CHECK_FALSE(oldest->blend);
}

TEST_CASE("A script animation is held for fifteen seconds from its start", "[ClipHolds][animation]")
{
    const ClipTime start{};
    const auto until = ClipHeldUntil(start);
    CHECK(HoldsClip(until, start + std::chrono::milliseconds(14999)));
    CHECK_FALSE(HoldsClip(until, start + std::chrono::seconds(15)));
}
