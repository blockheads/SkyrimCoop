#include <catch2/catch.hpp>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Objects.h>
#include <inventory/rules/Pickup.h>
#include <party/rules/Ownership.h>
using namespace Coop;

TEST_CASE("A tap releases even a different player's grip", "[req:features/physics:R2]")
{
    const PlayerId sender{7};
    const Taker player{{SubjectId{8}, LifeId{1}}};
    const LooseItem cup{SubjectId{2}, StackKey{ItemId{5}}, true, Grip{PlayerId{2}, ActionId{88}}};
    const Take tap{cup.object, player.body, {cup.item, cup.count}, true};
    const auto result = DecideTake(sender, &player, &cup, tap, 0);
    REQUIRE(std::get<Taken>(result) == Taken{cup.object, cup.grip, sender, tap.seen, true});
    CHECK(std::get<Unavailable>(DecideTake(sender, nullptr, &cup, tap, 0)) ==
          Unavailable{cup.object, Reason::Ineligible});
    CHECK(std::get<Unavailable>(DecideTake(sender, &player, nullptr, tap, 0)) ==
          Unavailable{cup.object, Reason::Gone});
    CHECK(std::get<Unavailable>(DecideTake(sender, &player, &cup, tap, INT32_MAX)) ==
          Unavailable{cup.object, Reason::Overflow});
    const NativeGrip grip{cup.object, 1};
    CHECK(DecideClear(cup.object, {cup.object, {}}, grip) == ClearStep::Release);
    CHECK(DecideClear(cup.object, {cup.object, {}}, grip, NativeGrip{cup.object, 2}) == ClearStep::Done);
    CHECK(DecideClear(cup.object, {cup.object, {}}, {}) == ClearStep::WatchGrip);
    CHECK(DecideClear(cup.object, {}, {}) == ClearStep::Wait);
    CHECK(DecideClear(cup.object, {SubjectId{42}, true}, {}) == ClearStep::Remove);
    CHECK(DecideClear(cup.object, {{}, false}, {}) == ClearStep::Done);
}

TEST_CASE("A mismatched pickup returns the original roll and the host's entire stack", "[items][req:features/items:E1]")
{
    const Taker player{{SubjectId{8}, LifeId{3}}};
    LooseItem book{SubjectId{2}, StackKey{ItemId{5}}, true};
    book.item.owner = ItemId{9};
    book.count = 3;
    const Take tap{book.object, player.body, {StackKey{ItemId{4}}, 1}};

    const auto result = DecideTake(PlayerId{7}, &player, &book, tap, 0);
    const RollCorrection correction{player.body, tap.seen.item.base, {book.item, book.count}};
    CHECK(std::get<Unavailable>(result) == Unavailable{book.object, Reason::DifferentStack, 0, correction});
}

TEST_CASE("A final position may correct the same tick only for the current grip", "[physics]")
{
    const PlayerId sender{2};
    const Taker player{{SubjectId{8}, LifeId{1}}};
    const Pose pose{SubjectId{2}, ActionId{88}, 9, 10};
    const LooseItem item{pose.object, StackKey{ItemId{5}}, true, Grip{sender, pose.action}, pose};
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
    const LooseItem item{id, StackKey{ItemId{5}}, true, Grip{writer, action}, Pose{id, action, 4}};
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
    const LooseItem cup{SubjectId{2}, StackKey{ItemId{5}}, true};
    const Grab press{cup.object, player.body, 9};
    CHECK_FALSE(FreshPress(&player, {9}, press));
    CHECK_FALSE(FreshPress(nullptr, {}, press));
    CHECK(FreshPress(&player, {8}, press));
    const Taker locked{player.body, true, true};
    CHECK(FreshPress(&locked, {8}, press));
    CHECK(RefuseGrab(locked, {}, &cup) == Reason::Ineligible);
    CHECK(RefuseGrab(player, {8, SubjectId{3}}, &cup) == Reason::Held);
    CHECK_FALSE(RefuseGrab(player, {}, nullptr));
    auto gone = cup;
    gone.present = false;
    CHECK_FALSE(ResolvePlaced(cup.object, &gone, cup));
    CHECK_FALSE(ResolvePlaced(cup.object, &cup, gone));
    CHECK_FALSE(ResolvePlaced(SubjectId{3}, &cup, cup));
}

TEST_CASE("A drop's record follows only the binding a quest gave its lying item", "[items][party-items][req:features/items:E4]")
{
    const SubjectId id = DropId(ActionId{7});
    const LooseItem plain{.object = id, .item = StackKey{ItemId{5}}, .present = true, .count = 1, .drop = DropOrigin{}};
    auto seen = plain;
    seen.drop.reset();
    seen.item.alias = AliasId(0x39645, 11);
    seen.item.quest = true;
    const auto bound = ResolvePlaced(id, &plain, seen);
    REQUIRE(bound);
    CHECK(bound->item == seen.item);
    CHECK(bound->drop.has_value());

    auto other = seen;
    other.count = 2;
    CHECK_FALSE(ResolvePlaced(id, &plain, other));
    other = seen;
    other.item.owner = ItemId{17};
    CHECK_FALSE(ResolvePlaced(id, &plain, other));
    other = seen;
    other.item.base = ItemId{6};
    CHECK_FALSE(ResolvePlaced(id, &plain, other));
    other = seen;
    other.present = false;
    CHECK_FALSE(ResolvePlaced(id, &plain, other));
    auto retired = plain;
    retired.present = false;
    CHECK_FALSE(ResolvePlaced(id, &retired, seen));

    // A binding already on record is neither exchanged nor lost.
    auto known = seen;
    known.drop = DropOrigin{};
    other = seen;
    other.item.alias = AliasId(0x39645, 12);
    CHECK_FALSE(ResolvePlaced(id, &known, other));
    other.item = plain.item;
    CHECK_FALSE(ResolvePlaced(id, &known, other));
}

TEST_CASE("Only the original life may finish correcting a leveled reference", "[items][req:features/items:E1]")
{
    const SubjectId id{2};
    const RollCorrection roll{{SubjectId{8}, LifeId{1}}, ItemId{4}, {StackKey{ItemId{5}}, 1}};
    CHECK(DecideRoll(id, roll, {}, roll.actor) == RollStep::Wait);
    CHECK(DecideRoll(id, roll, {}, {}) == RollStep::Reject);
    LocalObject seen{{}, true, Quantity{StackKey{roll.previous}, 1}, true};
    CHECK(DecideRoll(id, roll, seen, roll.actor) == RollStep::Match);
    seen.stack->count = 2;
    CHECK(DecideRoll(id, roll, seen, roll.actor) == RollStep::Reject);
    seen.stack = roll.expected;
    CHECK(DecideRoll(id, roll, seen, roll.actor) == RollStep::Take);
}

TEST_CASE("A grant for an open hand returns its rest under the new action", "[physics]")
{
    const PlayerId here{8};
    const SubjectId cup{12};
    const LooseItem held{cup, StackKey{ItemId{3}}, true, Grip{here, ActionId{7}}};
    ObjectWork pending;
    pending.claim = Attempt{9, Pose{cup, {}, 1, 12}};
    const auto grant = DecideObject(here, nullptr, held, &pending);
    REQUIRE(grant);
    CHECK(grant->action == ObjectAction::Confirm);
    REQUIRE(grant->release);
    CHECK(grant->release->action == held.grip->action);
    CHECK(grant->release->x == 12);
    auto gone = held;
    gone.present = false;
    CHECK_FALSE(DecideObject(here, &gone, held, &pending));
}

TEST_CASE("An unapproved tap never blocks saving, but an outstanding grip or credit does", "[items]")
{
    ObjectWork work{RollCorrection{}};
    CHECK_FALSE(BlocksSave(work));
    work.claim = Attempt{1};
    CHECK(BlocksSave(work));
    work = {CollectStack{}};
    CHECK(BlocksSave(work));
    work = {RemoveReference{}};
    CHECK(BlocksSave(work));
    work.waiting = true;
    CHECK_FALSE(BlocksSave(work));
}

TEST_CASE("Only a grab grant can introduce a grip", "[physics]")
{
    LooseItem cup{SubjectId{12}, StackKey{ItemId{3}}, true};
    CHECK(CanPlace(cup));
    cup.grip = Grip{PlayerId{8}, ActionId{7}};
    CHECK_FALSE(CanPlace(cup));
}

TEST_CASE("A correction cannot displace the cleanup for a refused hand", "[physics]")
{
    const SubjectId cup{12};
    const NativeGrip hand{cup, 4};
    const Unavailable correction{cup, Reason::DifferentStack, 0, RollCorrection{}};
    const ObjectWork pending{RollCorrection{}, Attempt{3}, true};
    CHECK_FALSE(AfterRefusal(nullptr, &pending, hand, {cup, Reason::Held, 1}));
    const auto cleanup = AfterRefusal(nullptr, &pending, hand, {cup, Reason::Held, 3});
    REQUIRE(cleanup);
    REQUIRE(std::holds_alternative<ReleaseHand>(cleanup->step));
    CHECK_FALSE(cleanup->waiting);
    CHECK_FALSE(cleanup->claim);
    CHECK_FALSE(AfterRefusal(nullptr, &*cleanup, hand, correction));
}

TEST_CASE("The host's pick writes only a loaded, free, leveled item that shows another pick", "[physics]")
{
    // guest-loots-hosts-roll 20261220-064127: 64FEC host PotionStaminaLesser, guest PotionHealthLesser.
    const SubjectId id{2};
    const ItemId host{5};
    CHECK(DecideHostPick(id, host, {}) == RollStep::Wait); // the cell is not loaded here yet
    const LocalObject seen{{}, true, Quantity{StackKey{ItemId{4}}, 1}, true};
    CHECK(DecideHostPick(id, host, seen) == RollStep::Match);
    CHECK(DecideHostPick(id, ItemId{}, seen) == RollStep::Reject);
    CHECK(DecideHostPick(SubjectId{}, host, seen) == RollStep::Reject);
    auto same = seen;
    same.stack->item.base = host; // already the host's: the same roll twice writes nothing
    CHECK(DecideHostPick(id, host, same) == RollStep::Reject);
    auto held = seen;
    held.held = id;
    CHECK(DecideHostPick(id, host, held) == RollStep::Reject);
    auto gone = seen;
    gone.inWorld = false; // taken
    CHECK(DecideHostPick(id, host, gone) == RollStep::Reject);
    auto plain = seen;
    plain.leveled = false; // a placed item without XLIB has one base on every game
    CHECK(DecideHostPick(id, host, plain) == RollStep::Reject);
    auto missing = seen;
    missing.stack.reset();
    CHECK(DecideHostPick(id, host, missing) == RollStep::Reject);
}
