#include <cmath>
#include <catch2/catch.hpp>
#include <core/ReferenceTypes.h>
#include <limits>
#include <physics/rules/Authority.h>
#include <physics/rules/Keyframed.h>
#include <physics/BodyGroupTypes.h>
#include <physics/rules/Playback.h>

using namespace Coop;
namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife hand{SubjectId{9}, LifeId{1}};
constexpr SubjectId cell{17};
const BodySample plate{{SubjectId{0xAB}}, ActionId{4}, 700, BodyPhase::Loose, {cell}, {{{1, 2, 3}}}};
const BodySample corpse{{SubjectId{80}, LifeId{3}}, ActionId{6}, 800, BodyPhase::Dead,
                        {cell}, {{{11, 12, 13}}, {{23, 24, 25}}}};
} // namespace

TEST_CASE("A guest applies only the script motion types accepted by 56232", "[physics][motion]")
{
    for (uint32_t motion = 0; motion <= 7; ++motion)
    {
        const bool allowed = (motion >= 1 && motion <= 4) || motion == 6;
        CHECK(ValidSetting({plate.id.subject, motion, false}) == allowed);
    }
    CHECK_FALSE(ValidSetting({SubjectId{0xFF000001}, 4, true}));
}

TEST_CASE("A script's motion setting has a place only when keyframed, and a finite one", "[physics][motion]")
{
    const ObjectPose rack{0x1A, {10, 20, 30}, {0, 0, 1}};
    CHECK(ValidSetting({plate.id.subject, 4, false, rack}));
    CHECK_FALSE(ValidSetting({plate.id.subject, 1, false, rack}));
    auto wild = rack;
    wild.position[2] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(ValidSetting({plate.id.subject, 4, false, wild}));
    wild = rack;
    wild.rotation[0] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(ValidSetting({plate.id.subject, 4, false, wild}));
}

namespace
{
std::optional<KeyframedPose> K(const ObjectPose& aPlace, std::vector<PartPlace> aParts = {})
{
    return KeyframedPose{aPlace, std::move(aParts)};
}
} // namespace

TEST_CASE("The host sends a keyframed item's place once for each move a script makes", "[physics][placed]")
{
    const ObjectPose rack{0x1A, {10, 20, 30}, {0, 0, 1}};
    auto moved = rack;
    moved.position[2] = 140;
    const BodySetting held{plate.id.subject, 4, false};
    CHECK(PlaceToSend(held, false, K(rack)) == K(rack));
    CHECK_FALSE(PlaceToSend({plate.id.subject, 4, false, rack}, false, K(rack)));
    auto jitter = rack;
    jitter.position[0] += 0.2f;
    CHECK_FALSE(PlaceToSend({plate.id.subject, 4, false, rack}, false, K(jitter)));
    CHECK(PlaceToSend({plate.id.subject, 4, false, rack}, false, K(moved)) == K(moved));
    // A player's track already carries it; a dynamic item or an unread place sends nothing.
    CHECK_FALSE(PlaceToSend(held, true, K(rack)));
    CHECK_FALSE(PlaceToSend({plate.id.subject, 1, false}, false, K(rack)));
    CHECK_FALSE(PlaceToSend(held, false, std::nullopt));
    auto elsewhere = rack;
    elsewhere.cell = 0x1B;
    CHECK_FALSE(SamePlace(rack, elsewhere));
    // An angle read a whole turn apart is the same place.
    constexpr float cTurn = 6.28318531f;
    ObjectPose zero{0x1A, {10, 20, 30}, {0, 0, 0}}, full = zero;
    full.rotation[2] = cTurn;
    CHECK(SamePlace(zero, full));
    zero.rotation[2] = -0.1f;
    full.rotation[2] = cTurn - 0.1f;
    CHECK(SamePlace(zero, full));
    CHECK_FALSE(PlaceToSend({plate.id.subject, 4, false, zero}, false, K(full)));
    CHECK_FALSE(PlaceHere({plate.id.subject, 4, false, zero}, K(full)));
    full.rotation[2] = cTurn - 0.2f;
    CHECK_FALSE(SamePlace(zero, full));
}

TEST_CASE("A script's keyframe follows what a move's new 3D is", "[physics][placed]")
{
    CHECK(AfterNew3D(4, true, false, false) == SettingStep::Hold);
    CHECK(AfterNew3D(4, false, false, false) == SettingStep::Wait);
    CHECK(AfterNew3D(4, false, true, false) == SettingStep::Free);
    for (const bool dynamic : {true, false})
    {
        CHECK(AfterNew3D(4, !dynamic, dynamic, true) == SettingStep::End);
        CHECK(AfterNew3D(1, !dynamic, dynamic, false) == SettingStep::End);
    }
}

TEST_CASE("A stranded item returns to where it stood and is freed there once its ground is loaded",
          "[physics][req:features/physics:R1]")
{
    const ObjectPose stood{1, {1, 2, 3}, {}}, fallen{1, {60, 2, -61}, {1, 0, 0}};
    CHECK(NextStep({2, fallen, stood, false}, false) == StrandedStep::Return);
    CHECK(NextStep({2, fallen, stood, true}, false) == StrandedStep::Return);
    CHECK(NextStep({2, stood, stood, false}, false) == StrandedStep::Stay);
    CHECK(NextStep({2, stood, stood, true}, false) == StrandedStep::Free);
    // Outdoors its own cell says nothing of the one below. Indoors there is no other.
    CHECK(NextStep({2, stood, stood, false, true}, false) == StrandedStep::Stay);
    CHECK(NextStep({2, stood, stood, {}, true}, false) == StrandedStep::Free);
    CHECK(NextStep({2, stood, stood, {}, false}, false) == StrandedStep::Stay);
    CHECK(NextStep({2, fallen, stood, {}, true}, false) == StrandedStep::Return);
    // The host's setting says where it is and when it is free.
    CHECK(NextStep({2, fallen, stood, true}, true) == StrandedStep::Stay);
    CHECK(NextStep({2, stood, stood, true}, true) == StrandedStep::Stay);
}

TEST_CASE("A game puts its keyframed item at the host's place only when it is elsewhere", "[physics][placed]")
{
    const ObjectPose rack{0x1A, {10, 20, 30}, {0, 0, 1}};
    auto floor = rack;
    floor.position[2] = -80;
    const BodySetting placed{plate.id.subject, 4, false, rack};
    CHECK(PlaceHere(placed, K(floor)));
    CHECK_FALSE(PlaceHere(placed, K(rack)));
    CHECK_FALSE(PlaceHere(placed, std::nullopt));
    CHECK_FALSE(PlaceHere({plate.id.subject, 4, false}, K(floor)));
}

TEST_CASE("A keyframed item's parts go where the host's are, compared only within one model", "[physics][placed]")
{
    // A beehive's bottom fell on the guest before the keyframe.
    const ObjectPose hive{0x1A, {10, 20, 30}, {0, 0, 1}};
    const PartPlace top{{0, 0, 261}, {}}, hung{{0, 0, 216}, {}}, fallen{{11, 350, -134}, {0, 0.7071068f, 0, 0.7071068f}};
    const BodySetting held{plate.id.subject, 4, true, hive, {top, hung}};
    CHECK(PlaceHere(held, K(hive, {top, fallen})));
    CHECK_FALSE(PlaceHere(held, K(hive, {top, hung})));
    // Another model's parts are not compared; the reference's place still is.
    CHECK_FALSE(PlaceHere(held, K(hive, {fallen})));
    // The host sends again when only a part moved, not for a part within half a unit and half a degree.
    CHECK(PlaceToSend(held, false, K(hive, {top, fallen})) == K(hive, {top, fallen}));
    auto near = hung;
    near.position.z += 0.3f;
    CHECK_FALSE(PlaceToSend(held, false, K(hive, {top, near})));
    auto turned = hung;
    turned.rotation = {0, 0, 0.01f, 0.99995f};
    CHECK(PlaceToSend(held, false, K(hive, {top, turned})));
    // A quaternion and its negation are one turn.
    auto negated = hung;
    negated.rotation = {0, 0, 0, -1};
    CHECK_FALSE(PlaceHere(held, K(hive, {top, negated})));
    // Parts need a place, and each part a finite place and a unit turn.
    CHECK(ValidSetting(held));
    CHECK_FALSE(ValidSetting({plate.id.subject, 4, true, std::nullopt, {top}}));
    auto wild = held;
    wild.parts.back().position.z = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(ValidSetting(wild));
    wild = held;
    wild.parts.back().rotation = {0, 0, 0, 2};
    CHECK_FALSE(ValidSetting(wild));
}

TEST_CASE("A moving body may step into the next outdoor cell, never into a far one or a room", "[physics][border]")
{
    const auto at = [](SubjectId aCell, float aX) {
        auto sample = corpse;
        sample.root = {aCell, aX, 100};
        for (auto& part : sample.parts)
            part.position.x = aX;
        return sample;
    };
    const BodyTrack track{at(GeneratedCell(0x3c, 0, 0), 4090), guest};
    BodyFacts facts{host, guest, true, false, false, guest, true};
    const auto taken = [&](BodySample aNext) {
        aNext.tick = track.latest.tick + 16;
        const bool sample = AcceptBodySample(&track, guest, aNext, false);
        CHECK(DecideBody(facts, &track, {BodyChange::Rest, hand, aNext}).has_value() == sample);
        return sample;
    };
    CHECK(taken(at(GeneratedCell(0x3c, 1, 0), 4100)));
    CHECK_FALSE(taken(at(GeneratedCell(0x3c, 2, 0), 8200)));
    CHECK_FALSE(taken(at(cell, 4080)));

    auto next = at(GeneratedCell(0x3c, 1, 0), 4100);
    next.tick = track.latest.tick + 100;
    CHECK(BodyAt(track.latest, next, track.latest.tick + 20).root.cell == track.latest.root.cell);
    const auto over = BodyAt(track.latest, next, track.latest.tick + 80);
    CHECK(over.root.cell == next.root.cell);
    CHECK(over.root.x == Approx(4098));
    CHECK(SamePose(at(GeneratedCell(0x3c, 0, 0), 4095.9f), at(GeneratedCell(0x3c, 1, 0), 4096.1f)));
}

TEST_CASE("Trimming the pose keeps the ordering of a push across a rest and a new join", "[physics][placed]")
{
    BodyFacts facts{host, guest, true, false, false, {}, false, 1};
    facts.barrier = plate.action;
    BodyEdit edit{BodyChange::Touch, hand, plate};
    CHECK(DecideBody(facts, nullptr, edit));
    edit.sample.action = {};
    CHECK_FALSE(DecideBody(facts, nullptr, edit));
    facts.joinedAt = plate.action;
    CHECK(DecideBody(facts, nullptr, edit));
    edit.sample.action = ActionId{2};
    CHECK_FALSE(DecideBody(facts, nullptr, edit));
    LooseItem item{plate.id.subject, {}, true};
    item.pose.action = ActionId{9};
    facts.item = &item;
    edit.sample.action = plate.action;
    CHECK_FALSE(DecideBody(facts, nullptr, edit));
    edit.sample.action = item.pose.action;
    CHECK(DecideBody(facts, nullptr, edit));
}

TEST_CASE("Only the moving writer can spread, close or sample a whole group", "[physics][mover]")
{
    BodyFacts facts{host, guest, true, false, true, {}, false, 1};
    BodyTrack moving{plate, host};
    BodyEdit edit{BodyChange::Spread, hand, plate, corpse.id, corpse.action};
    CHECK_FALSE(DecideBody(facts, &moving, edit));
    moving.resting = true;
    CHECK(DecideBody(facts, &moving, edit));
    facts.sourceMoving = false;
    CHECK_FALSE(DecideBody(facts, &moving, edit));
    moving.resting = false;
    edit.change = BodyChange::Touch;
    CHECK(DecideBody(facts, &moving, edit));
    LooseItem held{plate.id.subject, {}, true, Grip{host, plate.action}};
    facts.item = &held;
    CHECK_FALSE(DecideBody(facts, &moving, edit));
    held.grip.reset();
    held.present = false;
    CHECK_FALSE(DecideBody(facts, &moving, edit));
    facts.item = nullptr;
    edit.change = BodyChange::Rest;
    CHECK_FALSE(DecideBody(facts, &moving, edit));
    ++edit.sample.tick;
    CHECK_FALSE(AcceptBodySample(&moving, guest, edit.sample, false));
    CHECK(AcceptBodySample(&moving, host, edit.sample, false));
    facts.sender = host;
    const auto rest = DecideBody(facts, &moving, edit);
    REQUIRE(rest);
    ++edit.sample.tick;
    CHECK_FALSE(AcceptBodySample(&*rest, host, edit.sample, false));
    edit.sample.parts.push_back({});
    CHECK_FALSE(AcceptBodySample(&moving, host, edit.sample, false));
    edit.sample.parts[0].linear.x = std::numeric_limits<float>::infinity();
    CHECK_FALSE(ValidBody(edit.sample));
    edit.sample = plate;
    edit.sample.parts[0].rotation.w = 0;
    CHECK_FALSE(ValidBody(edit.sample));
    CHECK_FALSE(PlacedBody(SubjectId{0xFF123456}));
    // A save-created item named from the loaded image, and one dropped while the party plays.
    CHECK(PlacedBody(ImageId(0xff000f87)));
    CHECK(PlacedBody(SubjectId{0xff00000000000011ULL}));
    CHECK_FALSE(PlacedBody(SubjectId{0xff00000000000000ULL}));
    CHECK_FALSE(PlacedBody(SubjectId{0xff800000000f0087ULL}));
}

TEST_CASE("A dead life can be dragged exclusively, released in flight, then handed back", "[physics][corpse-drag]")
{
    BodyFacts facts{host, guest, true, false, false, host, true};
    const BodyTrack fall{corpse, host};
    BodyEdit edit{BodyChange::Drag, hand, corpse};
    facts.returning = true;
    CHECK_FALSE(DecideBody(facts, &fall, edit));
    facts.returning = false;
    const auto held = DecideBody(facts, &fall, edit);
    REQUIRE(held);
    CHECK(held->dragger == hand);
    CHECK_FALSE(DecideBody(facts, &*held, edit));
    facts.handBusy = true;
    CHECK_FALSE(DecideBody(facts, &fall, edit));
    edit.change = BodyChange::Rest;
    CHECK_FALSE(DecideBody(facts, &*held, edit));
    edit.change = BodyChange::Release;
    const auto flight = DecideBody(facts, &*held, edit);
    REQUIRE(flight);
    CHECK_FALSE(flight->resting);
    CHECK(flight->writer == guest);
    edit.change = BodyChange::Rest;
    const auto rest = DecideBody(facts, &*flight, edit);
    REQUIRE(rest);
    CHECK(rest->writer == host);
    facts.dead = false;
    CHECK_FALSE(DecideBody(facts, &*flight, edit));
}

TEST_CASE("A bounce, a slow slide or one moving bone keeps a body in flight", "[physics][corpse-rest]")
{
    auto last = corpse;
    last.tick += 999;
    CHECK_FALSE(QuietBody(corpse, last));
    ++last.tick;
    last.parts.back().rotation.w = -1;
    CHECK(QuietBody(corpse, last));
    last.parts.back().position.z += 0.6f;
    CHECK_FALSE(QuietBody(corpse, last));
    auto turn = corpse;
    turn.parts[1].rotation = {1, 0, 0, 0};
    turn.tick += 100;
    CHECK_FALSE(QuietBody(corpse, turn));
    CHECK(BodyAt(corpse, turn, turn.tick + 1000) == turn);
    const auto mid = BodyAt(corpse, turn, turn.tick - 50);
    CHECK(mid.parts[1].rotation.x == Approx(0.70710678));
    CHECK(ValidBody(mid));
    CHECK(SteerGroup(corpse, turn, 0.2f)[1].angular.x == Approx(10.471976));
}

TEST_CASE("A jointed group is placed whole and asleep, again only within the settle window", "[physics][rest]")
{
    // MQ206's DesecratedStormCloak (CONT EBE06): its joints held it 0.4 to 0.9 degrees off the host's rest.
    auto chest = plate;
    chest.parts.push_back({{1, 2, 13}});
    const auto settle = [](float aAngle) { return BodyRotation{std::sin(aAngle / 2), 0, 0, std::cos(aAngle / 2)}; };
    BodyRead seen{chest, 1, true};
    seen.sample.parts.back().rotation = settle(0.012f);

    // A rest: placed whole and asleep, not placed and given a collide step as clutter is.
    CHECK(FollowRest(seen, chest, false, 400) == BodyWrite::PlaceAsleep);
    // Placed, the joints moved it: placed asleep again within the window, then left as it lies.
    CHECK(FollowRest(seen, chest, true, 520) == BodyWrite::PlaceAsleep);
    CHECK(FollowRest(seen, chest, true, kSettleMs) == BodyWrite::None);
    // On the pose: a refused sleep is tried again within the window; asleep there, nothing more.
    seen.sample = chest;
    CHECK(FollowRest(seen, chest, true, 520) == BodyWrite::Sleep);
    seen.awake = false;
    CHECK(FollowRest(seen, chest, true, 520) == BodyWrite::None);
    // A later flight: steered from where it sleeps (placed first if far).
    auto moving = chest;
    for (auto& part : moving.parts)
        part.position.x += 20;
    CHECK(FollowMotion(seen, moving, false) == BodyWrite::Steer);
    CHECK(FollowMotion(seen, moving, true) == BodyWrite::Steer);
    for (auto& part : moving.parts)
        part.position.x += 100;
    CHECK(FollowMotion(seen, moving, true) == BodyWrite::Place);

    // One body has no joints to hold it off: placed for its collide step, then steered within the settle window.
    BodyRead single{plate, 1, true};
    single.sample.parts.front().position.x += 0.7f;
    CHECK(FollowRest(single, plate, false, 400) == BodyWrite::Place);
    CHECK(FollowRest(single, plate, true, 520) == BodyWrite::Steer);
}

TEST_CASE("One loose body ends once, exactly on its rest and asleep", "[physics][rest]")
{
    // MQ206's bloody skull (MSTT 3E6A1) steered for 14 s at its rest, 1 degree turned; the inn's clutter for good.
    const auto turn = [](float aAngle) { return BodyRotation{std::sin(aAngle / 2), 0, 0, std::cos(aAngle / 2)}; };
    BodyRead seen{plate, 1, true};
    seen.sample.parts.front().position.x += 0.7f;
    // Off the rest: steered within the window, then put on it asleep in one step.
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::Steer);
    CHECK(FollowRest(seen, plate, true, kSettleMs) == BodyWrite::PlaceAsleep);
    // Near it (inside SamePose, 0.36 degrees turned), awake or asleep: put exactly on it at once.
    seen.sample = plate;
    seen.sample.parts.front().rotation = turn(0.0063f);
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::PlaceAsleep);
    seen.awake = false;
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::PlaceAsleep);
    // The same before any place: a rest that finds it asleep near, not exactly on it.
    CHECK(FollowRest(seen, plate, false, 400) == BodyWrite::PlaceAsleep);
    // Exactly on it and asleep: nothing to write.
    seen.sample = plate;
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::None);
    CHECK(FollowRest(seen, plate, false, 400) == BodyWrite::None);
    // Exactly on it and awake (after its collide step): slept there within the window, as before.
    seen.awake = true;
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::Sleep);
    CHECK(FollowRest(seen, plate, true, kSettleMs) == BodyWrite::None);
    // After its one place (the window counted from it), never placed again: an island that refuses its sleep or a
    // contact that turns it 1 degree gets only the sleep tried, then nothing.
    seen.sample.parts.front().rotation = turn(0.0175f);
    CHECK(KeepRest(seen, plate, false, kRestCorrections, 520) == BodyWrite::Sleep);
    CHECK(KeepRest(seen, plate, false, kRestCorrections, kSettleMs) == BodyWrite::None);
    seen.awake = false;
    CHECK(KeepRest(seen, plate, false, kRestCorrections, 520) == BodyWrite::None);
    // A jointed group and a living ragdoll keep their own rules.
    CHECK_FALSE(SingleBody(corpse));
    auto down = plate;
    down.phase = BodyPhase::Down;
    CHECK_FALSE(SingleBody(down));
    CHECK(SingleBody(plate));
}

TEST_CASE("A living ragdoll is not a jointed group: a knocked-down actor's rest is not placed asleep",
          "[physics][rest][knock]")
{
    // Every ragdoll has many parts. Only the dead and loose groups (a container's ragdoll) are placed whole and asleep.
    auto down = plate;
    down.phase = BodyPhase::Down;
    down.parts.push_back({{1, 2, 13}});
    BodyRead seen{down, 1, true};
    seen.sample.parts.back().position.x += 0.7f;
    CHECK(FollowRest(seen, down, false, 400) == BodyWrite::Place);
    CHECK(FollowRest(seen, down, true, 520) == BodyWrite::Steer);
    seen.sample = down;
    CHECK(FollowRest(seen, down, false, 400) == BodyWrite::Sleep);
    for (const auto phase : {BodyPhase::Rising, BodyPhase::Standing})
    {
        seen.sample.phase = down.phase = phase;
        seen.sample.parts.back().position.x += 0.7f;
        CHECK(FollowRest(seen, down, true, 520) == BodyWrite::Steer);
        seen.sample = down;
    }
    down.phase = seen.sample.phase = BodyPhase::Dead;
    seen.sample.parts.back().position.x += 0.7f;
    CHECK(FollowRest(seen, down, true, 520) == BodyWrite::PlaceAsleep);
}

TEST_CASE("Place once for rest, preserving the collision step and the get-up event", "[physics][rising]")
{
    BodyRead seen{plate, 1, true};
    seen.sample.parts.front().position.x += 4;
    CHECK(FollowRest(seen, plate, false, 0) == BodyWrite::Steer);
    CHECK(FollowRest(seen, plate, false, 500) == BodyWrite::Place);
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::Steer);
    seen.sample = plate;
    CHECK(FollowRest(seen, plate, true, 520) == BodyWrite::Sleep);
    CHECK(FollowRest(seen, plate, true, 2200) == BodyWrite::None);
    seen.sample = corpse;
    CHECK(FollowRest(seen, corpse, false, 0) == BodyWrite::PlaceAsleep);
    seen.held = true;
    CHECK(FollowRest(seen, corpse, false, 0) == BodyWrite::None);
    CHECK(ReplayKnock(BodyPhase::Standing, BodyPhase::Down, false) == KnockStep::Knock);
    CHECK(ReplayKnock(BodyPhase::Standing, BodyPhase::Down, true) == KnockStep::None);
    CHECK(ReplayKnock(BodyPhase::Standing, BodyPhase::Rising, false) == KnockStep::Knock);
    CHECK(ReplayKnock(BodyPhase::Standing, BodyPhase::Rising, true) == KnockStep::None);
    CHECK(ReplayKnock(BodyPhase::Down, BodyPhase::Down, true) == KnockStep::Hold);
    CHECK(ReplayKnock(BodyPhase::Down, BodyPhase::Standing, true) == KnockStep::Rise);
}

TEST_CASE("Dragging keeps dead players' gear on its noncollidable layer",
          "[physics][corpse-drag][req:party/between-players:R6]")
{
    using namespace Coop::BodyGroups;
    constexpr auto held = (uint32_t{kMovingFirst} << 16) | 15;
    constexpr auto bone = (uint32_t{kMovingFirst} << 16) | 32;
    for (const auto group : {uint32_t{kPlayed}, uint32_t{kMovingFirst + 1}})
    {
        const auto other = (group << 16) | 32;
        CHECK(Decide(held, other) == Meet::kEngine);
        CHECK(Decide(other, held) == Meet::kEngine);
        CHECK(Decide(bone, other) == Meet::kCollide);
    }
    CHECK(Decide((uint32_t{kPlayed} << 16) | 15, bone) == Meet::kEngine);
}

TEST_CASE("Shared collision groups stay together and preserve the native filter", "[physics]")
{
    using namespace Coop::BodyGroups;
    MovingGroups groups;
    const auto bone = groups.Take(23);
    CHECK(groups.Take(23) == bone);
    const auto other = groups.Take(0);
    constexpr uint32_t played = uint32_t{kPlayed} << 16;
    CHECK(Decide(played, 4) == Meet::kPass);
    CHECK(Decide(played, 32) == Meet::kEngine);
    CHECK(Decide(played, uint32_t{other} << 16) == Meet::kCollide);
    CHECK(Decide(uint32_t{bone} << 16, uint32_t{bone} << 16) == Meet::kEngine);
    groups.Give(bone);
    groups.Give(other);
    CHECK(groups.InUse() == 1);
    groups.Give(bone);
    CHECK(groups.InUse() == 0);
}

TEST_CASE("An older action cannot take a newer flight or cross an unseen rest",
          "[physics][authority][req:general/own-game-first:R4]")
{
    BodyFacts facts{host, guest, true, false, false, {}, false, 1};
    facts.latestRest = ActionId{21};
    facts.barrier = ActionId{13};
    BodyEdit edit{BodyChange::Touch, hand, plate};
    CHECK_FALSE(DecideBody(facts, nullptr, edit));
    edit.sample.action = ActionId{22};
    CHECK_FALSE(DecideBody(facts, nullptr, edit));
    edit.sample.action = facts.latestRest;
    CHECK(DecideBody(facts, nullptr, edit));
    auto rest = SetDown(plate, host);
    rest.latest.action = facts.barrier;
    CHECK(DecideBody(facts, &rest, edit));
    rest.resting = false;
    rest.latest.action = ActionId{25};
    CHECK_FALSE(DecideBody(facts, &rest, edit));
    edit.sample.action = rest.latest.action;
    CHECK(DecideBody(facts, &rest, edit));
}

TEST_CASE("A copy's ragdoll takes up its owner's flight over 0.2 s", "[physics][ragdoll-start]")
{
    auto standing = corpse, goal = corpse;
    for (auto& part : goal.parts)
        part.position.x += 60;
    const float half = 0.75f; // the arm is 1.5 radians further round on the owner's game
    goal.parts[1].rotation = {std::sin(half), 0, 0, std::cos(half)};
    const FlightStart start{standing, goal, 1000};
    const auto angle = [](const BodySample& aSample) {
        return 2 * std::atan2(aSample.parts[1].rotation.x, aSample.parts[1].rotation.w);
    };

    const auto begun = TakeUp(start, goal, 1000);
    CHECK(begun.parts[0].position.x == Approx(standing.parts[0].position.x));
    CHECK(angle(begun) == Approx(0).margin(1e-5));

    // The flight goes on meanwhile: the gap shrinks on top of it.
    auto later = goal;
    for (auto& part : later.parts)
        part.position.x += 100;
    const auto halfway = TakeUp(start, later, 1100);
    CHECK(halfway.parts[0].position.x == Approx(later.parts[0].position.x - 30));
    CHECK(angle(halfway) == Approx(0.75));

    CHECK(TakeUp(start, later, 1000 + kTakeUpMs) == later);
    // q and -q are one pose: no turn the long way round.
    auto same = start;
    same.seen = same.goal;
    for (auto* value : {&same.seen.parts[1].rotation.x, &same.seen.parts[1].rotation.w})
        *value = -*value;
    CHECK(angle(TakeUp(same, goal, 1000)) == Approx(1.5));
    // Another bone map: nothing to blend.
    auto fewer = start;
    fewer.seen.parts.pop_back();
    CHECK(TakeUp(fewer, later, 1000) == later);
}

TEST_CASE("A body shoved off its exact rest is put back within its rest's window and a count",
          "[physics][rest][req:features/physics:R1]")
{
    // A bottle placed exactly on its rest was shoved 4 units by the bottles it woke.
    BodyRead seen{plate, 1, true};
    seen.sample.parts.front().position.z += 4;
    CHECK(KeepRest(seen, plate, false, 0, 600) == BodyWrite::PlaceAsleep);
    CHECK(KeepRest(seen, plate, false, kRestCorrections - 1, 600) == BodyWrite::PlaceAsleep);
    // A count a rest, and the rest's own window.
    CHECK(KeepRest(seen, plate, false, kRestCorrections, 600) != BodyWrite::PlaceAsleep);
    CHECK(KeepRest(seen, plate, false, 0, kSettleMs) != BodyWrite::PlaceAsleep);

    // Slowly tipping off it in an island something keeps awake is no shove: put back whatever the count.
    auto& part = seen.sample.parts.front();
    part.position.z = plate.parts.front().position.z + 0.6f;
    part.linear = {0, 0, 1.5f};
    CHECK(KeepRest(seen, plate, false, kRestCorrections, 600) == BodyWrite::PlaceAsleep);
    // Held still there by a contact, or already faster: the count stands.
    part.linear = {};
    CHECK(KeepRest(seen, plate, false, kRestCorrections, 600) == BodyWrite::Sleep);
    part.linear = {0, 0, 5};
    CHECK(KeepRest(seen, plate, false, kRestCorrections, 600) == BodyWrite::Sleep);
}

TEST_CASE("A settled single body asleep off its rest is put back on it by its repair", "[physics][rest][req:features/physics:R1]")
{
    // warehouse_traps_hurt_both: past the window, a late push leaves a rock asleep 2 to 7 units off.
    BodyRead seen{plate, 1, false};
    seen.sample.parts.front().position.z += 4;
    CHECK(KeepRest(seen, plate, true, 0, kSettleMs) == BodyWrite::PlaceAsleep);
    // On it (the loose tolerance): nothing.
    auto near = seen;
    near.sample.parts.front().position.z = plate.parts.front().position.z + 0.4f;
    CHECK(KeepRest(near, plate, true, 0, kSettleMs) == BodyWrite::None);
    // Still being pushed, or in a hand: left alone.
    auto moving = seen;
    moving.sample.parts.front().linear = {0, 0, 30};
    CHECK(KeepRest(moving, plate, true, 0, kSettleMs) == BodyWrite::None);
    auto held = seen;
    held.held = true;
    CHECK(KeepRest(held, plate, true, 0, kSettleMs) == BodyWrite::None);
}

TEST_CASE("Another game's hold takes a copy from its record only once its first pose shows", "[physics][held]")
{
    CHECK(PlaysHold(true, true, false, true));   // The holder's own: its hand moves it.
    CHECK(PlaysHold(true, false, true, true));   // Shown: the hand's pose holds it.
    CHECK_FALSE(PlaysHold(true, false, false, true)); // Not yet shown: its record still holds it up.
    CHECK(PlaysHold(true, false, false, false)); // No record to play.
    CHECK(PlaysHold(false, false, true, true));  // Let go: the hand's last poses are still shown.
    CHECK_FALSE(PlaysHold(false, false, false, false));
}

TEST_CASE("A still copy waits for a moving track's first point to be due", "[physics][mover]")
{
    // The push's first point is 8.5 units off the rest and arrives 0.13 s before it is due.
    const BodySample seen{{SubjectId{0x40}}, ActionId{3}, 1000, BodyPhase::Loose, {}, {{{-243, 2035, 6976}}}};
    CHECK(AwaitFirstPoint(seen, false, 1500, 1370));
    CHECK_FALSE(AwaitFirstPoint(seen, false, 1500, 1500)); // due
    CHECK_FALSE(AwaitFirstPoint(seen, true, 1500, 1370));  // a rest is placed as before
    auto moving = seen;
    moving.parts.front().linear.x = 170;
    CHECK_FALSE(AwaitFirstPoint(moving, false, 1500, 1370)); // a copy in motion keeps following
}

TEST_CASE("A still body's copy stays on its last point until a frame before its first move", "[physics][mover]")
{
    // A keepalive 234 ms before the first moving sample must not spread its 8.5-unit step.
    const BodySample still{{SubjectId{0x40}}, ActionId{3}, 1000, BodyPhase::Loose, {}, {{{-243, 2035, 6976}}}};
    auto moving = still;
    moving.tick = 1234;
    moving.parts.front().position.x = -234.6f;
    moving.parts.front().linear.x = 507;
    const auto hold = HoldStill(still, moving);
    REQUIRE(hold);
    CHECK(hold->tick == 1218);
    CHECK(hold->parts.front().position.x == -243);
    // Within a send interval, from a moving point, or to a still one: played as sent.
    auto soon = moving;
    soon.tick = 1045;
    CHECK_FALSE(HoldStill(still, soon));
    CHECK_FALSE(HoldStill(moving, [&] { auto next = moving; next.tick = 1400; return next; }()));
    auto rest = still;
    rest.tick = 1300;
    CHECK_FALSE(HoldStill(still, rest));
}
