#include <catch2/catch.hpp>
#include <movement/rules/Display.h>
#include <movement/rules/HostTrack.h>
#include <movement/rules/Recording.h>
using namespace Coop;

namespace
{
constexpr PlayerId kHost{1}, kBen{2}, kCy{3};
constexpr WorldId kWorld{4};
constexpr ActorLife kBody{SubjectId{10}, LifeId{2}}, kOther{SubjectId{11}, LifeId{3}},
    kNewLife{SubjectId{10}, LifeId{5}};
const Location kRoad{SubjectId{23}, 12, 4};
const ActorKey kKey{kWorld, kBody, 0x14, 2, 3, 4};

ActorSample Sample(uint64_t aTick, float aX = 12)
{
    return {kBody, ActionId{8}, aTick, {SubjectId{23}, aX, 4}};
}

PathTrack Path(std::deque<ActorSample> aPoints)
{
    return {.state = {aPoints.back(), kBen}, .points = std::move(aPoints)};
}

Representation Row(PlayerId aOwner, bool aDead)
{
    Representation row;
    row.record.owner = aOwner;
    row.record.actor.body = kBody;
    row.record.actor.state.dead = aDead;
    row.binding = kKey;
    return row;
}
} // namespace

TEST_CASE("A fallen body takes only a rest and only from its writer", "[movement][kill-move]")
{
    const ActorRole living{kBody, kBen};
    const MotionState track{Sample(100), kCy};
    const MotionEdit rest{MotionChange::Rest, Sample(140)}, teleport{MotionChange::Teleport, Sample(140)};
    CHECK_FALSE(DecideEdit(&kBody, &living, &track, kCy, kHost, teleport));
    CHECK_FALSE(DecideEdit(&kBody, &living, &track, kBen, kHost, rest));
    const auto settled = DecideEdit(&kBody, &living, &track, kCy, kHost, rest);
    REQUIRE(settled);
    CHECK(settled->writer == kHost);
    CHECK(DecideEdit(nullptr, &living, &track, kCy, kHost, teleport));
}

TEST_CASE("A fall keeps sampling after its actor died and belongs to one life", "[movement][kill-move]")
{
    const ActorRole dead{kBody, kBen, true, false};
    const MotionState track{Sample(100), kCy};
    CHECK(TakesSample(&kBody, &dead, &track, kCy, Sample(120)));
    CHECK_FALSE(TakesSample(nullptr, &dead, &track, kCy, Sample(120)));
    CHECK_FALSE(TakesSample(&kNewLife, &dead, &track, kCy, Sample(120)));
    CHECK_FALSE(TakesSample(&kBody, &dead, &track, kBen, Sample(120)));

    CHECK(WriterOfFall(&kBody, &track, kBody, kBen) == kCy);
    CHECK(WriterOfFall(&kBody, &track, kNewLife, kBen) == kBen);
    CHECK(WriterOfFall(&kBody, nullptr, kBody, kBen) == kBen);
    CHECK(WriterOfFall(nullptr, &track, kBody, kBen) == kBen);
}

TEST_CASE("Only the current driver's last position ends a ride", "[movement][mounts]")
{
    const MotionState track{Sample(100), kBen, false, kOther};
    CHECK(KeepsLastDrive(&track, kOther, Sample(130)));
    CHECK_FALSE(KeepsLastDrive(&track, kBody, Sample(130)));
    CHECK_FALSE(KeepsLastDrive(&track, kOther, Sample(90)));
    CHECK_FALSE(KeepsLastDrive(nullptr, kOther, Sample(130)));
}

TEST_CASE("An ordinary fall starts where the host last knew the actor", "[movement][death]")
{
    const MotionState track{Sample(100), kCy, false, kOther};
    const auto fall = OpenFall(&track, kBody, kBen);
    REQUIRE(fall);
    CHECK(*fall == MotionState{ActorSample{kBody, {}, 0, kRoad}, kBen});
    CHECK_FALSE(OpenFall(&track, kNewLife, kBen));
    CHECK_FALSE(OpenFall(nullptr, kBody, kBen));
}

TEST_CASE("A corpse track follows the physics group and a lost writer leaves it at rest", "[movement][physics]")
{
    BodyTrack group{{{kBody.actor, kBody.life}, ActionId{9}, 50, BodyPhase::Dead, kRoad}, kCy, false, kOther};
    const auto state = FollowCorpse(group);
    REQUIRE(state);
    CHECK(*state == MotionState{{kBody, ActionId{9}, 50, kRoad}, kCy, false, kOther});
    group.latest.phase = BodyPhase::Down;
    CHECK_FALSE(FollowCorpse(group));

    const auto rest = SettleFall(kBody, &*state, kCy, kHost);
    REQUIRE(rest);
    CHECK(*rest == MotionState{ActorSample{kBody, {}, 0, kRoad}, kHost, true});
    CHECK_FALSE(SettleFall(kBody, &*state, kBen, kHost));
    CHECK_FALSE(SettleFall(kBody, &*rest, kHost, kHost));
    CHECK_FALSE(SettleFall(kBody, nullptr, kCy, kHost));

    CHECK(SnapshotMotion(*state).latest.tick == 50);
    auto still = *state;
    still.resting = true;
    CHECK(SnapshotMotion(still).latest.tick == 0);
}

TEST_CASE("Playback, a ragdoll and an unplaced inherited rest are not recorded", "[movement]")
{
    ActorSource source{kBody};
    auto track = Path({Sample(100)});
    track.state.writer = kHost;
    track.state.resting = track.jump = true;
    CHECK(RecordsSource(source, nullptr, false, kHost));
    CHECK_FALSE(RecordsSource(source, nullptr, true, kHost));
    CHECK_FALSE(RecordsSource(source, &track, false, kHost));
    CHECK(RecordsSource(source, &track, false, kBen));
    track.jump = false;
    CHECK(RecordsSource(source, &track, false, kHost));
    source.playback = kBen;
    CHECK_FALSE(RecordsSource(source, nullptr, false, kHost));

    source = {kBody};
    CHECK_FALSE(MovesActively(source, {}));
    CHECK(MovesActively(source, kBody));
    source.fighting = true;
    CHECK(MovesActively(source, {}));
    const auto drive = LastDrive(source, kBody, &track, kHost, kRoad, 160);
    REQUIRE(drive);
    CHECK(*drive == Sample(160));
    CHECK_FALSE(LastDrive(source, kBody, &track, kBen, kRoad, 160));
    CHECK_FALSE(LastDrive(source, kOther, &track, kHost, kRoad, 160));
    CHECK_FALSE(LastDrive(source, kBody, nullptr, kHost, kRoad, 160));
    CHECK(CarriedLight(kBody, kBody, 7) == 7);
    CHECK_FALSE(CarriedLight(kOther, kBody, 7));
}

TEST_CASE("One player with an unknown place keeps every actor at full detail", "[movement]")
{
    CopyView view;
    const std::map<SubjectId, PathTrack> tracks{{kBody.actor, Path({Sample(100)})}};
    view.actors[kBody.actor] = Row(kBen, false);
    view.actors[kBody.actor].record.player = true;
    CHECK(PartyPlaces(view, tracks, 2) == std::vector{kRoad});
    CHECK(PartyPlaces(view, tracks, 1).empty());
    view.actors[kOther.actor].record.actor.body = kOther;
    CHECK(PartyPlaces(view, tracks, 2).size() == 1);
    view.actors[kOther.actor].record.player = true;
    CHECK(PartyPlaces(view, tracks, 2).empty());
}

TEST_CASE("A passenger's path ignores collisions until they land, drive or die", "[movement][mounts]")
{
    const auto seat = NextSeat({}, kBody, kRoad, 100, false, true, false);
    REQUIRE(seat);
    CHECK_FALSE(PlaybackPlace(kRoad, seat).collides);
    CHECK(PlaybackPlace(kRoad, {}).collides);
    CHECK(NextSeat(seat, kBody, kRoad, 500, false, false, false));
    CHECK_FALSE(NextSeat(seat, kBody, kRoad, 2100, false, false, false));
    CHECK_FALSE(NextSeat(seat, kBody, kRoad, 500, false, false, true));
    CHECK_FALSE(NextSeat(seat, kBody, kRoad, 500, true, true, false));
    CHECK_FALSE(NextSeat({}, kBody, kRoad, 500, false, false, false));
}

TEST_CASE("This game records only the fall it writes of another player's registered corpse", "[movement][kill-move]")
{
    MotionState track{Sample(100), kHost};
    auto row = Row(kBen, true);
    CHECK(RecordsCopyFall(track, &row, false, kHost));
    CHECK_FALSE(RecordsCopyFall(track, &row, true, kHost));
    CHECK_FALSE(RecordsCopyFall(track, &row, false, kBen));
    CHECK_FALSE(RecordsCopyFall(track, nullptr, false, kHost));
    row.binding.reset();
    CHECK_FALSE(RecordsCopyFall(track, &row, false, kHost));
    row = Row(kHost, true);
    CHECK_FALSE(RecordsCopyFall(track, &row, false, kHost));
    row = Row(kBen, false);
    CHECK_FALSE(RecordsCopyFall(track, &row, false, kHost));
    track.resting = true;
    row = Row(kBen, true);
    CHECK_FALSE(RecordsCopyFall(track, &row, false, kHost));
}

TEST_CASE("A copy counts as placed once its model lands or something else holds it", "[copy-step][movement]")
{
    auto track = Path({Sample(100)});
    CHECK_FALSE(IsPositioned(kKey, nullptr, false, kHost));
    CHECK_FALSE(IsPositioned(kKey, &track, false, kHost));
    CHECK(IsPositioned(kKey, &track, true, kHost));
    CHECK(IsPositioned(kKey, &track, false, kBen));
    track.landed = kKey;
    CHECK(IsPositioned(kKey, &track, false, kHost));
    track.jump = true;
    CHECK_FALSE(IsPositioned(kKey, &track, false, kHost));
    CHECK_FALSE(IsPositioned(kKey, &track, false, kBen));
    track.attached = true;
    CHECK(IsPositioned(kKey, &track, false, kHost));
    auto next = kKey;
    next.body = kNewLife;
    CHECK_FALSE(IsPositioned(next, &track, true, kHost));
}

TEST_CASE("A late point restarts, predicts or simply extends the shown path", "[copy-clock][movement]")
{
    auto track = Path({Sample(100), Sample(116)});
    CHECK(DecideJoin(track, Sample(116), 120) == JoinStep::Restart);
    CHECK(DecideJoin(track, Sample(132), 110) == JoinStep::Follow);
    CHECK(DecideJoin(track, Sample(132), 120) == JoinStep::Predict);
    track.predicted = kRoad;
    CHECK(DecideJoin(track, Sample(132), 120) == JoinStep::Follow);
    auto start = Path({Sample(100)});
    CHECK(DecideJoin(start, Sample(250), 200) == JoinStep::Follow);
    CHECK(DecideJoin(start, Sample(250), 201) == JoinStep::Predict);
    CHECK(DecideJoin(start, Sample(150), 160) == JoinStep::Predict);
    start.jump = true;
    CHECK(DecideJoin(start, Sample(150), 160) == JoinStep::Follow);
}

TEST_CASE("An inherited position takes this game's clock and a live sample can date it earlier",
          "[copy-clock][movement]")
{
    auto track = Path({Sample(100)});
    CHECK(InheritedTick(nullptr, 80, 90) == 80);
    CHECK(InheritedTick(&track, 80, 90) == 90);
    CHECK(InheritedTick(&track, 80, 70) == 80);
    CHECK(InheritedTick(&track, 120, 130) == 120);
    CHECK_FALSE(RewindInherited(track, 90, 95));
    track.state.latest.tick = 0;
    CHECK(RewindInherited(track, 90, 95) == 90);
    CHECK(RewindInherited(track, 100, 95) == 95);
    CHECK_FALSE(RewindInherited(track, 101, 95));
}

TEST_CASE("A finished walk reaches its end and a resting path never runs past it", "[copy-clock][movement]")
{
    auto track = Path({Sample(100, 0), Sample(200, 10)});
    CHECK(TargetAt(track, 250).x == Approx(15));
    const MotionState rest{Sample(220, 12), kBen, true};
    CHECK(KeepsPath(&track, rest));
    CHECK_FALSE(KeepsPath(nullptr, rest));
    const auto start = Path({Sample(100)});
    CHECK_FALSE(KeepsPath(&start, rest));
    track.state.resting = true;
    CHECK(TargetAt(track, 250).x == Approx(10));
    CHECK_FALSE(KeepsPath(&track, rest));
}

TEST_CASE("The shown path drops passed points and corrects only a real difference", "[copy-clock][movement]")
{
    auto track = Path({Sample(100, 0), Sample(200, 10), Sample(300, 20), Sample(400, 30)});
    CHECK(PointsToDrop(track, 199) == 0);
    CHECK(PointsToDrop(track, 200) == 1);
    CHECK(PointsToDrop(track, 900) == 2);
    std::deque<ActorSample> many;
    for (uint64_t tick = 1; tick <= 260; ++tick)
        many.push_back(Sample(1000 + tick));
    CHECK(PointsToDrop(Path(many), 0) == 4);

    CHECK_FALSE(Hitched(track, 100, 350));
    CHECK(Hitched(track, 100, 351));
    CHECK_FALSE(Hitched(Path({Sample(100)}), 100, 351));
    track.jump = true;
    CHECK_FALSE(Hitched(track, 100, 351));

    track.correction = {150, 100, 1};
    CHECK(Recorrect(track, 150) == track.correction);
    track.predicted = TargetAt(track, 150);
    CHECK(Recorrect(track, 150) == track.correction);
    track.predicted->x += 4;
    const auto next = Recorrect(track, 150);
    CHECK(next.start == 150);
    CHECK(next.x == Approx(5)); // Measured from the path itself, not from the old correction.
}

TEST_CASE("Standing up ends a ragdoll and a replaced life keeps its own history", "[movement][physics]")
{
    BodyTrack group;
    group.latest.id = {kBody.actor, kBody.life};
    group.latest.phase = BodyPhase::Down;
    CHECK(DecideRagdoll(group) == RagdollStep::Fall);
    group.latest.phase = BodyPhase::Standing;
    CHECK(DecideRagdoll(group) == RagdollStep::Stand);
    group.latest.id.life = {};
    CHECK(DecideRagdoll(group) == RagdollStep::Ignore);

    MovementHistory history;
    CHECK(EndsHistory(history, kBody));
    history.sent = MovementReport{Sample(100)};
    CHECK(EndsHistory(history, kBody));
    CHECK_FALSE(EndsHistory(history, kNewLife));
    const MotionState first{Sample(100), kBen}, second{Sample(120), kCy};
    CHECK(ChangesWriter(&first, second));
    CHECK_FALSE(ChangesWriter(&first, first));
    CHECK_FALSE(ChangesWriter(nullptr, second));
}

TEST_CASE("A rider, a pair, a ragdoll and a fall each take placement from the path", "[copy-step][movement]")
{
    auto track = Path({Sample(100)});
    const std::vector<ActorLife> bodies{kBody}, none;
    CHECK(IsAttached(track.state.latest, kBody, none, none));
    CHECK(IsAttached(track.state.latest, {}, bodies, none));
    CHECK(IsAttached(track.state.latest, {}, none, bodies));
    CHECK_FALSE(IsAttached(track.state.latest, kOther, none, none));
    auto fallen = track.state.latest;
    fallen.place.lying = true;
    CHECK_FALSE(IsAttached(fallen, {}, none, bodies));
    CHECK(IsAttached(fallen, {}, bodies, none));

    const auto living = Row(kBen, false), dead = Row(kBen, true);
    const auto place = [&](const Representation* apRow, std::optional<ActorLife> aDriving, bool aRagdoll) {
        return DecidePlacement(track, apRow, aDriving, aRagdoll, kHost);
    };
    CHECK(place(&living, kBody, false) == BodyPlacement::Approach);
    CHECK(place(&living, {}, false) == BodyPlacement::Walk);
    CHECK(place(nullptr, {}, false) == BodyPlacement::Walk);
    CHECK(place(&living, {}, true) == BodyPlacement::Held);
    CHECK(place(&dead, {}, false) == BodyPlacement::Held);
    track.state.latest = fallen;
    track.jump = true;
    CHECK(place(&dead, {}, false) == BodyPlacement::Fall);
    track.attached = true;
    CHECK(place(&dead, {}, false) == BodyPlacement::Held);
    track.state.writer = kHost;
    CHECK(place(&living, kBody, false) == BodyPlacement::Granted);
}

TEST_CASE("A rebuilt model lands again and a recall without a tick counts as an arrival", "[copy-step][movement]")
{
    auto track = Path({Sample(100)});
    const Controller seen{kKey, kRoad};
    CHECK(NeedsLanding(track, seen, kHost));
    CHECK_FALSE(NeedsLanding(track, seen, kBen));
    CHECK_FALSE(NeedsLanding(track, {}, kHost));
    track.landed = kKey;
    track.landed.graph = 99;
    CHECK_FALSE(NeedsLanding(track, seen, kHost));
    auto far = kRoad;
    far.x += 65;
    CHECK(PlacesAsArrival(track, kRoad, far));
    CHECK_FALSE(PlacesAsArrival(track, kRoad, kRoad));
    track.jump = true;
    CHECK_FALSE(PlacesAsArrival(track, kRoad, kRoad));
    track.state.latest.tick = 0;
    CHECK(PlacesAsArrival(track, kRoad, kRoad));

    CHECK(HasLanded(seen, kKey, kRoad));
    CHECK_FALSE(HasLanded(seen, kKey, far));
    CHECK_FALSE(HasLanded(seen, track.landed, kRoad));
    CHECK_FALSE(HasLanded({}, kKey, kRoad));
}

TEST_CASE("A fallen actor is found locally first and a copy only under its own registration", "[kill-move][movement]")
{
    CopyView view;
    view.world = kWorld;
    view.here = kBen;
    const std::vector<ActorSource> sources{{kBody, 0x14}};
    Controller seen{kKey, kRoad};
    auto row = Row(kBen, true);
    const auto local = FindFallen(view, row, sources, seen);
    REQUIRE(local);
    CHECK(std::holds_alternative<ActorSource>(*local));
    const auto find = [&] { return FindFallen(view, row, {}, seen).has_value(); };
    CHECK(find());
    row.binding.reset();
    CHECK(find()); // Our own body needs no copy registration.
    view.here = kHost;
    CHECK_FALSE(FindFallen(view, row, sources, seen));
    row.binding = kKey;
    CHECK(find());
    seen.key.model = 0;
    row.binding = seen.key;
    CHECK_FALSE(find());
    row.record.player = true;
    CHECK(find());
    CHECK_FALSE(FindFallen(view, row, {}, {}));
}
