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
    const RemoveReference taken;
    CHECK(DecideClear(cup.object, {cup.object, {}}, grip, taken) == ClearStep::Release);
    CHECK(DecideClear(cup.object, {cup.object, {}}, grip, ReleaseHand{{cup.object, 2}}) == ClearStep::Done);
    CHECK(DecideClear(cup.object, {cup.object, {}}, {}, taken) == ClearStep::WatchGrip);
    CHECK(DecideClear(cup.object, {}, {}, taken) == ClearStep::Wait);
    CHECK(DecideClear(cup.object, {SubjectId{42}, true}, {}, taken) == ClearStep::Remove);
    CHECK(DecideClear(cup.object, {{}, false}, {}, taken) == ClearStep::Done);
}

TEST_CASE("A deleted item leaves whatever quest holds it, a taken item's reference may have a new quest",
          "[items][req:features/items:R2]")
{
    const SubjectId note{0x977FF};
    const auto alias = AliasId(0xD8E56, 5);
    LocalObject seen{.inWorld = true, .stack = Quantity{StackKey{ItemId{5}}, 1}};
    seen.stack->item.alias = alias;
    CHECK(DecideClear(note, seen, {}, RemoveReference{.deleted = true}) == ClearStep::Remove);
    CHECK(DecideClear(note, seen, {}, RemoveReference{}) == ClearStep::Done);
    CHECK(DecideClear(alias, seen, {}, RemoveReference{.deleted = true}) == ClearStep::Done);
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
    const auto first = NextSample(&item, writer, read, {}, 0, 0);
    REQUIRE(first);
    CHECK(first->action == action);
    CHECK(first->tick == 5);
    CHECK_FALSE(NextSample(&item, writer, read, first, 249, 0));
    CHECK(NextSample(&item, writer, read, first, 250, 0));
    read.rotation = {1, 0, 0, 0};
    const auto turned = NextSample(&item, writer, read, first, 0, 0);
    REQUIRE(turned);
    CHECK(turned->tick == 6);
    CHECK_FALSE(NextSample(&item, PlayerId{3}, read, first, 0, 0));
    read.rotation = {0, 0, 0, 0};
    CHECK_FALSE(NextSample(&item, writer, read, first, 0, 0));
    read.rotation = {0, 0, 0, 2};
    CHECK_FALSE(NextSample(&item, writer, read, first, 0, 0));
}

TEST_CASE("Only a guest's press and grab of a placed item are left to the host's script", "[loose]")
{
    LocalObject seen;
    CHECK_FALSE(LeftToScript(false, SubjectId{2}, seen));
    seen.blocked = true;
    CHECK(LeftToScript(false, SubjectId{2}, seen));
    CHECK_FALSE(LeftToScript(true, SubjectId{2}, seen));
    CHECK_FALSE(LeftToScript(false, DropId(ActionId{2}), seen));

    const Taker taker{.body = {SubjectId{7}, LifeId{1}}, .alive = true};
    const ScriptGrab grab{SubjectId{2}, taker.body};
    CHECK(TellGrab(false, &taker, nullptr, grab));
    CHECK_FALSE(TellGrab(true, &taker, nullptr, grab)); // Its own game told the scripts.
    CHECK_FALSE(TellGrab(false, &taker, nullptr, {SubjectId{2}, {SubjectId{7}, LifeId{2}}}));
    CHECK_FALSE(TellGrab(false, nullptr, nullptr, grab));
    LooseItem item{.object = SubjectId{2}};
    item.present = true;
    CHECK(TellGrab(false, &taker, &item, grab));
    item.present = false;
    CHECK_FALSE(TellGrab(false, &taker, &item, grab));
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
    // Each game rolled its own potion for one reference (64FEC).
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

TEST_CASE("A cell finishing load wakes waiting host picks, removals and unloaded placements alone", "[physics]")
{
    const ObjectWork pick{HostPick{ItemId{5}}, {}, true, Placement::None};
    CHECK_FALSE(AfterCellLoad(pick).waiting);

    const ObjectWork remove{RemoveReference{}, {}, true, Placement::None};
    CHECK_FALSE(AfterCellLoad(remove).waiting);

    const ObjectWork unloaded{{}, {}, false, Placement::Unloaded};
    CHECK(AfterCellLoad(unloaded).placement == Placement::Pending);

    // Menu/tap/grip steps do not wake on an unrelated cell load.
    const ObjectWork collect{CollectStack{}, {}, true, Placement::None};
    CHECK(AfterCellLoad(collect).waiting);
    const ObjectWork awaitRef{AwaitReference{}, {}, true, Placement::None};
    CHECK(AfterCellLoad(awaitRef).waiting);
    const ObjectWork release{ReleaseHand{}, {}, true, Placement::Free};
    CHECK(AfterCellLoad(release).waiting);
    CHECK(AfterCellLoad(release).placement == Placement::Free);
}

TEST_CASE("A held pose's tick is the writer's frame time, still after the last of its grip",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    const PlayerId writer{7};
    const ActionId action{33};
    const LooseItem granted{id, StackKey{ItemId{5}}, true, Grip{writer, action}, Pose{id, action, 0}};
    Pose read{id, {}, 0, 1, 2, 3};
    const auto first = NextSample(&granted, writer, read, {}, 0, 5000);
    REQUIRE(first);
    CHECK(first->tick == 5000);
    read.x = 4;
    // A frame time that does not advance still orders the pose after the last.
    const auto same = NextSample(&granted, writer, read, first, 0, 5000);
    REQUIRE(same);
    CHECK(same->tick == 5001);
    const auto later = NextSample(&granted, writer, read, first, 16, 5016);
    REQUIRE(later);
    CHECK(later->tick == 5016);
}

TEST_CASE("A hand that starts to move after a still spell sends where it rested until the previous frame",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    const Pose rest{id, ActionId{3}, 100, 1, 2, 3};
    Pose next = rest;
    next.tick = 400;
    CHECK_FALSE(StillUntil(std::vector{rest}, next, 384)); // Not moved.
    next.x = 4;
    const auto still = StillUntil(std::vector{rest}, next, 384);
    REQUIRE(still);
    CHECK(still->x == 1);
    CHECK(still->tick == 384);
    CHECK_FALSE(StillUntil(std::vector{rest}, next, 100)); // Sent at the previous frame already.
    CHECK_FALSE(StillUntil({}, next, 384));
}

TEST_CASE("A hand keeps its moves before the grant, at most a second's worth, and sends them under the grant",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    EarlyHold early{id, 4};
    Pose read{id, {}, 0, 1, 2, 3};
    CHECK_FALSE(KeepEarly(early, read, 0)); // No frame time, no order.
    CHECK(KeepEarly(early, read, 10));
    read.tick = 10;
    early.poses.push_back(read);
    CHECK_FALSE(KeepEarly(early, read, 20)); // Still, and no refresh due.
    CHECK(KeepEarly(early, read, 260));      // A still hand is refreshed.
    read.x = 5;
    CHECK_FALSE(KeepEarly(early, read, 10)); // Never two poses at one time.
    CHECK(KeepEarly(early, read, 26));
    read.tick = 26;
    early.poses.push_back(read);
    while (early.poses.size() < 62)
    {
        read.tick += 16;
        early.poses.push_back(read);
    }
    read.x = 9;
    CHECK(KeepEarly(early, read, 5000)); // Room for a still point and this one: 64.
    read.tick += 16;
    early.poses.push_back(read);
    read.x = 11;
    CHECK_FALSE(KeepEarly(early, read, 6000));

    const ActionId action{33};
    const LooseItem granted{id, StackKey{ItemId{5}}, true, Grip{PlayerId{2}, action}, Pose{id, ActionId{3}, 0}};
    const auto sent = GrantEarly(early, granted);
    REQUIRE(sent.size() == 63);
    CHECK(sent.front().action == action);
    CHECK(sent.front().tick == 10);
    CHECK(sent[1].x == 5);
    CHECK(sent.back().tick == 26 + 61 * 16);
    CHECK(GrantEarly(early, LooseItem{id, StackKey{ItemId{5}}, true}).empty());
    CHECK(GrantEarly(early, LooseItem{SubjectId{3}, StackKey{ItemId{5}}, true, Grip{PlayerId{2}, action}}).empty());
    CHECK(RefusesEarly(early, {id, Reason::Held, 4}));
    CHECK_FALSE(RefusesEarly(early, {id, Reason::Held, 3})); // A stale refusal of an older press.
    CHECK_FALSE(RefusesEarly(early, {SubjectId{3}, Reason::Held, 4}));
    auto behind = granted;
    behind.pose.tick = 26;
    CHECK(GrantEarly(early, behind).size() == 61);
}

TEST_CASE("A held copy shows the pose between the two around its presentation tick",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    const std::vector<TimedPose> points{{Pose{id, {}, 1, 0}, 100}, {Pose{id, {}, 2, 10}, 116}, {Pose{id, {}, 3, 20}, 132}};
    CHECK_FALSE(ShowHeld(points, 99).pose);
    CHECK(ShowHeld(points, 100).pose->x == 0);
    const auto between = ShowHeld(points, 124);
    CHECK(between.played == 1);
    CHECK(between.pose->x == 15);
    const auto last = ShowHeld(points, 500);
    CHECK(last.played == 2);
    CHECK(last.pose->x == 20);
    CHECK_FALSE(ShowHeld({}, 500).pose);
}

TEST_CASE("A held copy finishes a released grip at its rest and drops a changed one",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    const Grip grip{PlayerId{2}, ActionId{33}};
    HeldPlay play{grip};
    play.points.push_back({Pose{id, grip.action, 6}, 100});
    LooseItem item{id, StackKey{ItemId{5}}, true, grip, Pose{id, grip.action, 6}};
    CHECK(EndHeld(play, item) == HeldEnd::Keep);
    item.grip.reset();
    CHECK(EndHeld(play, item) == HeldEnd::Rest);
    item.pose.action = ActionId{40}; // A forced drop has a fresh action.
    CHECK(EndHeld(play, item) == HeldEnd::Drop);
    item.pose.action = grip.action;
    item.grip = Grip{PlayerId{3}, ActionId{41}};
    CHECK(EndHeld(play, item) == HeldEnd::Drop);
    item.grip.reset();
    item.present = false;
    CHECK(EndHeld(play, item) == HeldEnd::Drop);
    play.points.clear();
    item.present = true;
    CHECK(EndHeld(play, item) == HeldEnd::Drop);
}

TEST_CASE("A released hold's last steps end at the rest or within the release watch, never later",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    HeldPlay play{Grip{PlayerId{2}, ActionId{33}}};
    play.points = {{Pose{id, {}, 1, 0}, 100}, {Pose{id, {}, 2, 10}, 116}};
    CHECK_FALSE(TailDone(play, true, 5000)); // Still held.
    play.released = 1000;
    CHECK_FALSE(TailDone(play, true, 1010));
    // A writer time far ahead keeps nothing held past the watch.
    play.points.back().at = UINT64_MAX;
    CHECK_FALSE(TailDone(play, false, 1499));
    CHECK(TailDone(play, false, 1500));
    play.points.pop_back();
    CHECK(TailDone(play, true, 1010)); // At the rest.
}

TEST_CASE("A release's rest follows a hand held still until the frame before it",
          "[physics][held][req:features/physics:R1]")
{
    const SubjectId id{2};
    const TimedPose last{Pose{id, {}, 5, 27}, 1215};
    const Pose rest{id, {}, 1315, 42};
    const auto points = RestPoints(last, rest, 1315);
    REQUIRE(points.size() == 2);
    CHECK(points[0].pose.x == 27);
    CHECK(points[0].at == 1314);
    CHECK(points[1].pose.x == 42);
    CHECK(points[1].at == 1315);
    CHECK(RestPoints(last, Pose{id, {}, 1315, 27}, 1315).size() == 1); // Let go where it was.
    CHECK(RestPoints(last, rest, 1000).front().at == 1216);            // Never before the last point.
    CHECK(SamePlace(Pose{id, {}, 1, 27}, Pose{id, {}, 9, 27}));
    CHECK_FALSE(SamePlace(Pose{id, {}, 1, 27}, Pose{id, {}, 1, 28}));
}
