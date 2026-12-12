#include <catch2/catch.hpp>
#include <inventory/rules/Take.h>
using namespace Coop;

TEST_CASE("A tap releases even a different player's grip", "[req:features/physics:R2]")
{
    const Taker player{{SubjectId{8}, LifeId{1}}};
    const LooseItem cup{SubjectId{2}, ItemId{5}, true, Grip{PlayerId{2}, ActionId{88}}};
    const Take tap{cup.object, player.body, {cup.item, cup.count}};
    REQUIRE(std::get<Taken>(DecideTake(&player, &cup, tap, 0)).released == cup.grip);
    CHECK_FALSE(std::holds_alternative<Taken>(DecideTake(nullptr, &cup, tap, 0)));
    CHECK_FALSE(std::holds_alternative<Taken>(DecideTake(&player, nullptr, tap, 0)));
    CHECK_FALSE(std::holds_alternative<Taken>(DecideTake(&player, &cup, tap, INT32_MAX)));
    const NativeGrip grip{cup.object, 1};
    CHECK(DecideClear(cup.object, {cup.object, {}}, grip) == ClearStep::Release);
    CHECK(DecideClear(cup.object, {cup.object, {}}, grip, NativeGrip{cup.object, 2}) == ClearStep::Done);
    CHECK(DecideClear(cup.object, {cup.object, {}}, {}) == ClearStep::WatchGrip);
    CHECK(DecideClear(cup.object, {}, {}) == ClearStep::Wait);
    CHECK(DecideClear(cup.object, {SubjectId{42}, true}, {}) == ClearStep::Remove);
    CHECK(DecideClear(cup.object, {{}, false}, {}) == ClearStep::Done);
}

TEST_CASE("A final position may correct the same tick only for the current grip", "[physics]")
{
    const PlayerId sender{2};
    const Taker player{{SubjectId{8}, LifeId{1}}};
    const Pose pose{SubjectId{2}, ActionId{88}, 9, 10};
    const LooseItem item{pose.object, ItemId{5}, true, Grip{sender, pose.action}, pose};
    Release release{player.body, pose};
    release.rest.x = 13;
    CHECK_FALSE(AcceptPose(&item, sender, release.rest));
    CHECK(DecideRelease(&player, &item, sender, release) == release.rest);
    release.rest.tick = 8;
    CHECK(DecideRelease(&player, &item, sender, release) == pose);
    release.rest.action = ActionId{87};
    CHECK_FALSE(DecideRelease(&player, &item, sender, release));
}

TEST_CASE("Only the first held Activate attempt on a placed item consumes the pending tap",
          "[physics][req:features/physics:E3]")
{
    CHECK(ConsumeFailedHold(false, true, true, true));
    CHECK_FALSE(ConsumeFailedHold(true, true, true, true));
    CHECK_FALSE(ConsumeFailedHold(false, false, true, true));
    CHECK_FALSE(ConsumeFailedHold(false, true, false, true));
    CHECK_FALSE(ConsumeFailedHold(false, true, true, false));
}

TEST_CASE("A stationary grip refreshes after packet loss and rejects invalid orientations",
          "[physics][req:features/physics:R1]")
{
    const PlayerId writer{2};
    const SubjectId id{8};
    const ActionId action{33};
    const LooseItem item{id, ItemId{5}, true, Grip{writer, action}, Pose{id, action, 4}};
    Pose read{id, {}, 0, 1, 2, 3};
    const auto first = NextSample(&item, writer, read, {});
    REQUIRE(first);
    CHECK(first->action == action);
    CHECK(first->tick == 5);
    CHECK_FALSE(NextSample(&item, writer, read, first, 249));
    CHECK(NextSample(&item, writer, read, first, 250));
    read.rotation = {1, 0, 0, 0};
    const auto turned = NextSample(&item, writer, read, first);
    REQUIRE(turned);
    CHECK(turned->tick == 6);
    CHECK_FALSE(NextSample(&item, PlayerId{3}, read, first));
    read.rotation = {0, 0, 0, 0};
    CHECK_FALSE(NextSample(&item, writer, read, first));
    read.rotation = {0, 0, 0, 2};
    CHECK_FALSE(NextSample(&item, writer, read, first));
}

TEST_CASE("A hand remembers the last press even when it is empty", "[physics][req:general/once:R1]")
{
    const Taker player{{SubjectId{8}, LifeId{1}}};
    const LooseItem cup{SubjectId{2}, ItemId{5}, true};
    const Grab press{cup.object, player.body, 9};
    CHECK_FALSE(FreshPress(&player, {9}, press));
    CHECK_FALSE(FreshPress(nullptr, {}, press));
    CHECK(FreshPress(&player, {8}, press));
    CHECK(RefuseGrab({}, &cup, nullptr) == Reason::Gone);
    CHECK(RefuseGrab({8, SubjectId{3}}, &cup, &cup) == Reason::Held);
    CHECK_FALSE(RefuseGrab({}, nullptr, &cup));
    auto gone = cup;
    gone.present = false;
    CHECK_FALSE(ResolvePlaced(cup.object, &gone, cup));
    CHECK_FALSE(ResolvePlaced(cup.object, &cup, gone));
    CHECK_FALSE(ResolvePlaced(SubjectId{3}, &cup, cup));
}

TEST_CASE("Only the original life may finish correcting a leveled reference", "[items][req:features/items:E1]")
{
    const SubjectId id{2};
    const RollCorrection roll{{SubjectId{8}, LifeId{1}}, ItemId{4}, {ItemId{5}, 1}};
    CHECK(DecideRoll(id, roll, {}, roll.actor) == RollStep::Wait);
    CHECK(DecideRoll(id, roll, {}, {}) == RollStep::Reject);
    LocalObject seen{{}, true, Quantity{roll.previous, 1}, true};
    CHECK(DecideRoll(id, roll, seen, roll.actor) == RollStep::Match);
    seen.stack->count = 2;
    CHECK(DecideRoll(id, roll, seen, roll.actor) == RollStep::Reject);
    seen.stack = roll.expected;
    CHECK(DecideRoll(id, roll, seen, roll.actor) == RollStep::Take);
}
