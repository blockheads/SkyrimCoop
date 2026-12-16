#include <catch2/catch.hpp>
#include <physics/BodyGroupTypes.h>
#include <physics/rules/HostFlight.h>
#include <physics/rules/LocalFlight.h>
using namespace Coop;

namespace
{
constexpr PlayerId kHost{1}, kBen{2}, kCy{3};
constexpr SubjectId kCell{17};
constexpr ActorLife kHand{SubjectId{9}, LifeId{1}}, kFallen{SubjectId{80}, LifeId{3}};
constexpr BodyId kPlate{SubjectId{0xAB}}, kBucket{SubjectId{0xAC}}, kBones{kFallen.actor, kFallen.life};

BodySample Loose(uint64_t aTick = 700, float aX = 1)
{
    return {kPlate, ActionId{4}, aTick, BodyPhase::Loose, {kCell}, {{{aX, 2, 3}}}};
}

BodySample Bones(BodyPhase aPhase, uint64_t aTick = 800)
{
    return {kBones, ActionId{6}, aTick, aPhase, {kCell}, {{{11, 12, 13}}, {{23, 24, 25}}}};
}

LooseItem Item(uint64_t aAction, std::optional<Grip> aGrip = {}, bool aPresent = true)
{
    LooseItem item{kPlate.subject, {}, aPresent, aGrip};
    item.pose.action = ActionId{aAction};
    return item;
}
} // namespace

TEST_CASE("A newer hold or drop takes an object from its old stream", "[physics][hand-flight]")
{
    const BodyTrack track{Loose(), kBen};
    const auto older = Item(3), newer = Item(5), held = Item(3, Grip{kBen, ActionId{3}}), gone = Item(3, {}, false);
    CHECK(IsAvailable(kPlate, nullptr, nullptr, nullptr));
    CHECK(IsAvailable(kPlate, nullptr, &older, &track));
    CHECK(IsAvailable(kPlate, nullptr, &newer, nullptr));
    CHECK_FALSE(IsAvailable(kPlate, nullptr, &newer, &track));
    CHECK_FALSE(IsAvailable(kPlate, nullptr, &held, nullptr));
    CHECK_FALSE(IsAvailable(kPlate, nullptr, &gone, nullptr));
    CHECK_FALSE(IsAvailable({SubjectId{0xFF000001}}, nullptr, nullptr, nullptr));
    CHECK(CurrentFlight(&track, &older) == &track);
    CHECK(CurrentFlight(&track, nullptr) == &track);
    CHECK_FALSE(CurrentFlight(&track, &newer));

    const ActorRole actor{kFallen, kBen}, next{{kFallen.actor, LifeId{4}}, kBen};
    CHECK(IsAvailable(kBones, &actor, nullptr, nullptr));
    CHECK_FALSE(IsAvailable(kBones, &next, nullptr, nullptr));
    CHECK_FALSE(IsAvailable(kBones, nullptr, nullptr, nullptr));
}

TEST_CASE("A push spreads only from what its sender holds or moves now", "[physics][mover]")
{
    const BodyEdit edit{BodyChange::Spread, kHand, {}, kPlate, ActionId{4}};
    const auto held = Item(2, Grip{kBen, ActionId{4}});
    BodyTrack track{Loose(), kBen};
    CHECK(MovesSource(kBen, edit, &held, nullptr, false));
    CHECK_FALSE(MovesSource(kCy, edit, &held, nullptr, false));
    CHECK(MovesSource(kBen, edit, nullptr, &track, true));
    CHECK_FALSE(MovesSource(kBen, edit, nullptr, &track, false));
    CHECK_FALSE(MovesSource(kCy, edit, nullptr, &track, true));
    track.latest.action = ActionId{5};
    CHECK_FALSE(MovesSource(kBen, edit, nullptr, &track, true));
    track = {Loose(), kBen, true};
    CHECK_FALSE(MovesSource(kBen, edit, nullptr, &track, true));
}

TEST_CASE("An edit must come from the player's present body and a refusal repeats the truth", "[physics][corpse-drag]")
{
    BodyFacts facts{kHost, kBen, true, false, false, kBen, true};
    facts.barrier = ActionId{6};
    const BodyEdit drag{BodyChange::Drag, kHand, Bones(BodyPhase::Dead)};
    CHECK(AnswerEdit(kHand, facts, nullptr, true, drag).install);
    CHECK_FALSE(AnswerEdit(kFallen, facts, nullptr, true, drag).install);
    CHECK_FALSE(AnswerEdit({}, facts, nullptr, true, {BodyChange::Drag, {}, Bones(BodyPhase::Dead)}).install);
    facts.dragging = true; // One corpse at a time.
    const BodyTrack track{Bones(BodyPhase::Dead), kCy, true};
    const auto refused = AnswerEdit(kHand, facts, &track, true, drag);
    CHECK_FALSE(refused.install);
    CHECK(refused.echo);
    CHECK_FALSE(AnswerEdit(kHand, facts, &track, false, drag).echo);
    CHECK_FALSE(AnswerEdit(kHand, facts, nullptr, true, drag).echo);

    CHECK(BodyOwner({kFallen, kBen, true, true}, kCy) == kBen);
    CHECK(BodyOwner({kFallen, kBen, true, false}, kCy) == kCy);
    CHECK(RestBarrier(kPlate, {}, ActionId{8}) == ActionId{8});
    CHECK(RestBarrier(kPlate, ActionId{5}, ActionId{8}) == ActionId{5});
    CHECK(RestBarrier(kBones, {}, ActionId{8}) == ActionId{});
    CHECK(UsesKnownParts(&track, BodyChange::Rest));
    CHECK_FALSE(UsesKnownParts(&track, BodyChange::Touch));
    CHECK_FALSE(UsesKnownParts(nullptr, BodyChange::Rest));
    CHECK(LiveParts(BodyRead{Loose()}, kCell) == 1);
    CHECK(LiveParts(BodyRead{Loose()}, SubjectId{18}) == 0);
    CHECK(LiveParts({}, kCell) == 0);
}

TEST_CASE("A question about a pose gets the known track, the live pose or a refusal", "[physics][placed]")
{
    const BodyTrack track{Loose(), kBen};
    CHECK(DecideRestQuery(kPlate, true, &track) == RestQuery::Echo);
    CHECK(DecideRestQuery(kPlate, true, nullptr) == RestQuery::Inspect);
    CHECK(DecideRestQuery(kPlate, false, &track) == RestQuery::Refuse);
    CHECK(DecideRestQuery(kBones, true, &track) == RestQuery::Refuse);
    BodyRead read{Loose()};
    const auto rest = GrantRest(read, kHost, 900);
    REQUIRE(rest);
    CHECK(rest->resting);
    CHECK(rest->writer == kHost);
    CHECK(rest->latest.tick == 900);
    read.sample.parts.front().linear.x = 20;
    const auto moving = GrantRest(read, kHost, 900);
    REQUIRE(moving);
    CHECK_FALSE(moving->resting);
    CHECK(moving->latest.parts.front().linear.x == 20);
    read.sample.parts.clear();
    CHECK_FALSE(GrantRest(read, kHost, 900));
    CHECK_FALSE(GrantRest({}, kHost, 900));
}

TEST_CASE("A lost flight ends by what the body was doing", "[physics][rising]")
{
    const auto down = CloseFlight(Bones(BodyPhase::Down), kBen, kHost);
    CHECK(down.resting);
    CHECK(down.writer == kBen);
    CHECK(KeepsPlacement(down));
    const auto up = CloseFlight(Bones(BodyPhase::Rising), kBen, kHost);
    CHECK(up.latest.phase == BodyPhase::Standing);
    CHECK(up.latest.parts.empty());
    CHECK(up.writer == kHost);
    CHECK(EndsBody(up));
    CHECK_FALSE(KeepsPlacement(up));
    CHECK(CloseFlight(Loose(), kBen, kHost).writer == kHost);
    CHECK_FALSE(KeepsPlacement({Loose(), kBen}));

    BodyTrack drag{Bones(BodyPhase::Dead), kBen, false, kHand};
    FlightFacts facts{true, kHand, true, 1000, 3000};
    CHECK(DecideFlight(&drag, facts) == FlightStep::Keep);
    facts.now = 3001;
    CHECK(DecideFlight(&drag, facts) == FlightStep::Close);
    facts.now = 900;
    CHECK(DecideFlight(&drag, facts) == FlightStep::Keep);
    facts.eligible = false;
    CHECK(DecideFlight(&drag, facts) == FlightStep::Close);
    facts.eligible = true;
    facts.hand = kFallen;
    CHECK(DecideFlight(&drag, facts) == FlightStep::Close);
    drag.dragger = {};
    CHECK(DecideFlight(&drag, facts) == FlightStep::Keep);
    facts.available = false;
    CHECK(DecideFlight(&drag, facts) == FlightStep::Discard);

    CHECK(ClosesOnLeave(drag, kBen, true));
    CHECK_FALSE(ClosesOnLeave(drag, kBen, false));
    CHECK_FALSE(ClosesOnLeave(drag, kCy, true));
    CHECK_FALSE(SweepsTrack(drag, false));
    drag.resting = true;
    CHECK(SweepsTrack(drag, false));
    CHECK_FALSE(SweepsTrack(drag, true));
}

TEST_CASE("The body sweep starts immediately and schedules one second from each observation", "[physics]")
{
    CHECK(NextBodySweep(0, 0) == 1000);
    CHECK_FALSE(NextBodySweep(999, 1000));
    CHECK(NextBodySweep(1000, 1000) == 2000);
    CHECK(NextBodySweep(3100, 1000) == 4100);
}

TEST_CASE("A settled pose is dropped once the world holds it, a corpse only once it unloads", "[physics][placed]")
{
    const BodyTrack loose{Loose(), kHost, true}, moving{Loose(), kHost}, corpse{Bones(BodyPhase::Dead), kHost, true};
    BodyRead seen{Loose()};
    CHECK(DecideRestFate(&loose, loose, &seen) == RestFate::Trim);
    CHECK(DecideRestFate(&loose, loose, nullptr) == RestFate::Trim);
    CHECK(DecideRestFate(&moving, loose, &seen) == RestFate::Keep);
    CHECK(DecideRestFate(nullptr, loose, &seen) == RestFate::Keep);
    auto later = loose;
    later.latest.action = ActionId{9};
    CHECK(DecideRestFate(&later, loose, &seen) == RestFate::Keep);
    seen.held = true;
    CHECK(DecideRestFate(&loose, loose, &seen) == RestFate::Keep);
    seen = {Loose(700, 9)};
    CHECK(DecideRestFate(&loose, loose, &seen) == RestFate::Keep);
    const BodyRead bones{Bones(BodyPhase::Dead)};
    CHECK(DecideRestFate(&corpse, corpse, &bones) == RestFate::Keep);
    CHECK(DecideRestFate(&corpse, corpse, nullptr) == RestFate::Drop);

    CHECK(SavesRest(loose, true));
    CHECK_FALSE(SavesRest(loose, false));
    CHECK_FALSE(SavesRest(moving, true));
    CHECK_FALSE(SavesRest(corpse, true));
    CHECK(SavesBody(moving, true));
    CHECK(SavesBody(corpse, true));
    CHECK_FALSE(SavesBody({Bones(BodyPhase::Down), kBen}, true));
    CHECK_FALSE(SavesBody(moving, false));
    CHECK(SendsToArrival(loose, false, true));
    CHECK_FALSE(SendsToArrival(loose, true, true)); // Its save file has it.
    CHECK(SendsToArrival(moving, true, true));
    CHECK(SendsToArrival(corpse, true, true));
    CHECK_FALSE(SendsToArrival(corpse, true, false));
}

TEST_CASE("Clutter samples spend a viewer's budget while an actor's go straight out", "[physics]")
{
    CHECK(DecideRelay(BodyPhase::Dead, kHost, kHost, false) == BodyRelay::Direct);
    CHECK(DecideRelay(BodyPhase::Loose, kHost, kHost, false) == BodyRelay::Nobody);
    CHECK(DecideRelay(BodyPhase::Loose, kHost, kHost, true) == BodyRelay::Budgeted);
    CHECK(DecideRelay(BodyPhase::Loose, kBen, kHost, false) == BodyRelay::Budgeted);
    CHECK(BudgetsFor(kCy, kBen, kHost));
    CHECK_FALSE(BudgetsFor(kBen, kBen, kHost));
    CHECK_FALSE(BudgetsFor(kHost, kBen, kHost));
    CHECK(BonesOwnActor(false, true, false));
    CHECK(BonesOwnActor(false, false, true));
    CHECK_FALSE(BonesOwnActor(false, false, false));
    CHECK(MarksReturn({kFallen, kBen, true, false}));
    CHECK_FALSE(MarksReturn({kFallen, kBen, true, true}));
}

TEST_CASE("A script's motion type lasts as long as its model and a keyframe ends the flight", "[physics][motion]")
{
    const ModelSetting keyed{{kPlate.subject, 4, false}, 50}, loose{{kPlate.subject, 1, false}, 50};
    CHECK(DecideSetting(keyed, nullptr, 50) == SettingStep::TakeOver);
    CHECK(DecideSetting(loose, nullptr, 50) == SettingStep::Apply);
    CHECK(DecideSetting(loose, &keyed, 50) == SettingStep::Apply);
    CHECK(DecideSetting(loose, &loose, 50) == SettingStep::Ignore);
    CHECK(DecideSetting(loose, nullptr, 51) == SettingStep::Ignore);
    CHECK(DecideSetting({{kPlate.subject, 1}, 0}, nullptr, 0) == SettingStep::Ignore);
    CHECK(DecideSetting({{kPlate.subject, 7}, 50}, nullptr, 50) == SettingStep::Ignore);
    CHECK(SettingStands(keyed, 50));
    CHECK_FALSE(SettingStands(keyed, 51));
    CHECK(NeedsMotion(51, 50));
    CHECK_FALSE(NeedsMotion(50, 50));
    CHECK_FALSE(NeedsMotion(0, 50));
}

TEST_CASE("A carrier's release opens a short watch on its own flight", "[physics][hand-flight]")
{
    const Grip prior{kBen, ActionId{5}};
    CHECK(DecideItem(Item(5, {}, false), &prior) == ItemStep::Remove);
    CHECK(DecideItem(Item(5, prior), nullptr) == ItemStep::Hold);
    CHECK(DecideItem(Item(5), &prior) == ItemStep::Release);
    CHECK(DecideItem(Item(6), &prior) == ItemStep::Leave);
    CHECK(DecideItem(Item(5), nullptr) == ItemStep::Leave);
    const Grip nobody{{}, ActionId{5}};
    CHECK(DecideItem(Item(5), &nobody) == ItemStep::Leave);
    CHECK(WatchRelease(prior, kBen, 100).stage == BodyStage::ReleasedHere);
    CHECK(WatchRelease(prior, kCy, 100).stage == BodyStage::ReleasedAway);
    CHECK(WatchRelease(prior, kCy, 100).until == 600);
}

TEST_CASE("A grant is dropped when older or held and a lost drag must let go", "[physics][corpse-drag]")
{
    const BodyTrack track{Loose(), kBen};
    auto newer = track;
    newer.latest.action = ActionId{5};
    CHECK(AcceptsTrack(nullptr, track, false));
    CHECK(AcceptsTrack(&track, newer, false));
    CHECK_FALSE(AcceptsTrack(&newer, track, false));
    CHECK_FALSE(AcceptsTrack(nullptr, track, true));
    CHECK(AcceptsTrack(nullptr, {Bones(BodyPhase::Dead), kBen}, true));
    CHECK_FALSE(AcceptsTrack(nullptr, {}, false));
    CHECK(LatestRest(ActionId{2}, {Loose(), kHost, true}) == ActionId{4});
    CHECK(LatestRest(ActionId{9}, {Loose(), kHost, true}) == ActionId{9});
    CHECK(LatestRest(ActionId{2}, track) == ActionId{2});
    CHECK(LatestRest(ActionId{2}, {Bones(BodyPhase::Dead), kHost, true}) == ActionId{2});

    const BodyTrack drag{Bones(BodyPhase::Dead), kBen, false, kHand};
    CHECK(LosesDrag(&drag, {}, kBen));
    CHECK_FALSE(LosesDrag(&drag, kHand, kBen));
    CHECK_FALSE(LosesDrag(&drag, {}, kCy));
    CHECK_FALSE(LosesDrag(nullptr, {}, kBen));
    CHECK(StaysKnocked(true, {Bones(BodyPhase::Rising), kBen}));
    CHECK_FALSE(StaysKnocked(true, {Bones(BodyPhase::Down), kBen}));
    CHECK_FALSE(StaysKnocked(false, {Bones(BodyPhase::Rising), kBen}));
    CHECK(KeepsAnchor(BodyStage::AxisY));
    CHECK(KeepsAnchor(BodyStage::AwaitingPlacement));
    CHECK_FALSE(KeepsAnchor(BodyStage::Watching));

    MotionState root{{kFallen, ActionId{7}, 0}, kHost, true};
    const auto landed = DecideTakeover(&drag, root, kBen);
    CHECK(landed.replaced);
    CHECK(landed.landed);
    CHECK(landed.refused);
    root.latest.tick = 5;
    root.driver = kHand;
    const auto moved = DecideTakeover(&drag, root, kBen);
    CHECK(moved.replaced);
    CHECK_FALSE(moved.landed);
    CHECK_FALSE(moved.refused);
    root.latest.action = ActionId{6};
    CHECK_FALSE(DecideTakeover(&drag, root, kBen).replaced);
    CHECK_FALSE(DecideTakeover(nullptr, root, kBen).replaced);
}

TEST_CASE("The one who started a fall owns the corpse and the owner a living one", "[physics][kill-move]")
{
    CopyView view;
    view.here = kBen;
    auto& record = view.actors[kFallen.actor].record;
    record.owner = kCy;
    record.actor.body = kFallen;
    record.actor.state.dead = true;
    const MotionState root{{kFallen, {}, 1}, kBen};
    CHECK(OwnsBody(view, &root, Bones(BodyPhase::Dead)));
    CHECK_FALSE(OwnsBody(view, nullptr, Bones(BodyPhase::Dead)));
    CHECK_FALSE(OwnsBody(view, &root, Bones(BodyPhase::Down)));
    record.actor.state.dead = false;
    CHECK_FALSE(OwnsBody(view, &root, Bones(BodyPhase::Down)));
    record.owner = kBen;
    CHECK(OwnsBody(view, nullptr, Bones(BodyPhase::Down)));
    record.actor.body.life = LifeId{9};
    CHECK_FALSE(OwnsBody(view, nullptr, Bones(BodyPhase::Down)));
    CHECK_FALSE(OwnsBody({}, nullptr, Bones(BodyPhase::Down)));
}

TEST_CASE("Only an undragged ragdoll rests by lying still", "[physics][corpse-rest]")
{
    BodyTrack track{Bones(BodyPhase::Dead, 1000), kBen};
    const auto anchor = Bones(BodyPhase::Dead, 1000);
    auto now = Bones(BodyPhase::Dead, 2000);
    CHECK(DecideRecord(track, anchor, now).work == RecordWork::Rest);
    track.dragger = kHand;
    CHECK(DecideRecord(track, anchor, now).work == RecordWork::Send);
    track.dragger = {};
    now.parts.front().position.x += 5;
    const auto moved = DecideRecord(track, anchor, now);
    CHECK(moved.work == RecordWork::Send);
    CHECK(moved.anchor);
    now.tick = 1001;
    CHECK(DecideRecord(track, anchor, now).work == RecordWork::Keep);
    now.phase = BodyPhase::Down;
    CHECK(DecideRecord(track, anchor, now).work == RecordWork::Ignore);
    CHECK_FALSE(DecideRecord(track, anchor, now).anchor);
    CHECK(DecideRecord({Loose(1000), kBen}, Loose(1000), Loose(2000)).work == RecordWork::Send);
}

TEST_CASE("Only this game's still, free clutter joins a pile", "[physics][pile]")
{
    BodyRead read{Loose()};
    BodyTrack track{Loose(), kBen};
    const auto joins = [&](BodyStage aStage = BodyStage::Watching) {
        return JoinsPile(read, aStage, &track, Loose(), kBen);
    };
    CHECK(joins());
    CHECK_FALSE(joins(BodyStage::AwaitingReply));
    CHECK_FALSE(JoinsPile(read, BodyStage::Watching, nullptr, Loose(), kBen));
    CHECK_FALSE(JoinsPile(read, BodyStage::Watching, &track, Loose(700, 4), kBen));
    CHECK_FALSE(JoinsPile(read, BodyStage::Watching, &track, Loose(), kCy));
    track.resting = true;
    CHECK_FALSE(joins());
    track.resting = false;
    read.held = true;
    CHECK_FALSE(joins());
}

TEST_CASE("A push comes from what this player moves now, or from what it just let go", "[physics][mover]")
{
    const Grip mine{kBen, ActionId{5}}, theirs{kCy, ActionId{6}};
    const auto from = [&](std::vector<ContactSeen> aContacts, BodyWatch aWatch = {}, ContactSeen aAwaited = {}) {
        return AttributeContact(aWatch, aAwaited, aContacts, kBen);
    };
    auto contact = from({{kPlate, theirs}, {kBucket, mine}});
    CHECK(contact.source == kBucket);
    CHECK(contact.action == mine.action);
    contact = from({{.id = kBucket, .moving = mine, .gripped = true}}); // Still in the hand's old springs.
    CHECK(contact.source == kBucket);
    CHECK(contact.action == ActionId{});
    CHECK(from({{.id = kBucket, .moving = mine, .gripped = true, .held = true}}).action == mine.action);
    CHECK(from({{.id = kBucket, .touched = true}}).source == kBucket);
    CHECK(from({{.id = kBucket, .stage = BodyStage::ReleasedHere}}).source == kBucket);
    CHECK(from({{.id = kBucket, .stage = BodyStage::ReleasedAway}}).source == BodyId{});
    CHECK(from({{kPlate, theirs}}).source == BodyId{});

    const BodyWatch waiting{BodyStage::AwaitingSource, kBucket};
    contact = from({{.id = kPlate, .touched = true}}, waiting, {kBucket, mine});
    CHECK(contact.source == kBucket);
    CHECK(contact.action == mine.action);
    CHECK(from({}, waiting, {.id = kBucket, .moving = mine, .gripped = true}).action == ActionId{});
    CHECK(from({}, waiting, {kBucket, theirs}).action == ActionId{});

    const BodyTrack moving{Loose(), kCy}, resting{Loose(), kCy, true};
    CHECK(MovingGrip(kPlate, &mine, &moving) == mine);
    CHECK(MovingGrip(kPlate, nullptr, &moving) == Grip{kCy, ActionId{4}});
    CHECK_FALSE(MovingGrip(kPlate, nullptr, &resting));
    const Grip nobody;
    CHECK_FALSE(MovingGrip(kPlate, &nobody, nullptr));
}

TEST_CASE("Another player's hold is supported here and a free object cites the latest rest", "[physics][hand]")
{
    const BodyRead read{Loose()};
    const auto gone = Item(5, {}, false), free = Item(5), held = Item(5, Grip{kBen, ActionId{5}});
    CHECK(DecideItemUse(read.sample, nullptr) == ItemUse::Free);
    CHECK(DecideItemUse(read.sample, &free) == ItemUse::Free);
    CHECK(DecideItemUse(read.sample, &gone) == ItemUse::Ignore);
    CHECK(DecideItemUse(read.sample, &held) == ItemUse::Held);
    CHECK(DecideItemUse({}, nullptr) == ItemUse::Ignore);
    BodyCommand mine, theirs;
    PresentHold(mine, read, held, kBen);
    CHECK(mine.group == BodyGroup::Moving);
    CHECK_FALSE(mine.supported);
    PresentHold(theirs, read, held, kCy);
    CHECK(theirs.group == BodyGroup::Played);
    CHECK(theirs.supported);
    CHECK(FollowsNode({.nodeBehind = true}));
    CHECK_FALSE(FollowsNode({.held = true, .nodeBehind = true}));

    const BodyTrack moving{Loose(), kBen}, resting{Loose(), kHost, true}, bones{Bones(BodyPhase::Dead), kHost, true};
    CHECK(CitedAction(kPlate, &moving, nullptr, ActionId{9}, {}) == ActionId{4});
    CHECK(CitedAction(kPlate, &resting, nullptr, ActionId{9}, {}) == ActionId{9});
    CHECK(CitedAction(kPlate, nullptr, &free, ActionId{2}, {}) == ActionId{5});
    CHECK(CitedAction(kBones, &bones, nullptr, ActionId{9}, ActionId{3}) == ActionId{6});
    CHECK(CitedAction(kBones, nullptr, nullptr, ActionId{9}, ActionId{3}) == ActionId{3});
    CHECK(NeedsSource(kPlate, nullptr));
    CHECK_FALSE(NeedsSource(kPlate, &moving));
    CHECK_FALSE(NeedsSource(kBones, nullptr));
}

TEST_CASE("Playback waits for the matching fall and settles with the actor's get-up", "[physics][rising]")
{
    CHECK(DecideBodyReplay(BodyPhase::Standing, BodyPhase::Standing) == ReplayUse::Settle);
    CHECK(DecideBodyReplay(BodyPhase::Rising, BodyPhase::Standing) == ReplayUse::Wait);
    CHECK(DecideBodyReplay(BodyPhase::Standing, BodyPhase::Down) == ReplayUse::Wait);
    CHECK(DecideBodyReplay(BodyPhase::Down, BodyPhase::Dead) == ReplayUse::Wait);
    CHECK(DecideBodyReplay(BodyPhase::Dead, BodyPhase::Down) == ReplayUse::Wait);
    CHECK(DecideBodyReplay(BodyPhase::Dead, BodyPhase::Dead) == ReplayUse::Play);
    CHECK(DecideBodyReplay(BodyPhase::Loose, BodyPhase::Loose) == ReplayUse::Play);
    const BodyTrack rising{Bones(BodyPhase::Rising), kBen}, down{Bones(BodyPhase::Down), kBen};
    CHECK(ForgetsKnock(down, true));
    CHECK_FALSE(ForgetsKnock(rising, true));
    CHECK_FALSE(ForgetsKnock(down, false));
    CHECK(RemembersKnock(KnockStep::Knock, BodyPhase::Standing));
    CHECK(RemembersKnock(KnockStep::None, BodyPhase::Rising));
    CHECK_FALSE(RemembersKnock(KnockStep::None, BodyPhase::Standing));

    const auto active = AfterFollow(down, BodyStage::Watching, BodyWrite::Steer);
    CHECK(active.group == BodyGroup::Played);
    CHECK_FALSE(active.stage);
    const auto still = AfterFollow({Loose(), kHost, true}, BodyStage::Confirmed, BodyWrite::None);
    CHECK(still.group == BodyGroup::Original);
    CHECK(still.stage == BodyStage::Settled);
    CHECK(IsPlaced(BodyStage::Confirmed));
    CHECK_FALSE(IsPlaced(BodyStage::Watching));
}

TEST_CASE("A settled body is read once a poll and a vanished one waits for its return", "[physics][placed]")
{
    const BodyTrack corpse{Bones(BodyPhase::Dead), kHost, true}, loose{Loose(), kHost, true}, moving{Loose(), kBen};
    CHECK(DecideWatch(BodyStage::Watching, &loose, false) == WatchUse::Read);
    CHECK(DecideWatch(BodyStage::Settled, &loose, false) == WatchUse::Skip);
    CHECK(DecideWatch(BodyStage::Settled, &loose, true) == WatchUse::Read);
    CHECK(DecideWatch(BodyStage::Settled, &corpse, false) == WatchUse::Sleeping);
    CHECK(DecideWatch(BodyStage::Missing, nullptr, false) == WatchUse::Skip);

    CHECK(DecideSweep(BodyStage::Watching, nullptr, false, true) == SweepStep::Forget);
    CHECK(DecideSweep(BodyStage::Watching, nullptr, true, true) == SweepStep::Keep);
    CHECK(DecideSweep(BodyStage::Watching, nullptr, false, false) == SweepStep::Keep);
    CHECK(DecideSweep(BodyStage::Placed, &loose, false, true) == SweepStep::Missing);
    CHECK(DecideSweep(BodyStage::Watching, &moving, false, true) == SweepStep::Keep);
    CHECK(DecideSweep(BodyStage::Settled, &loose, false, true) == SweepStep::AskRest);
    CHECK(DecideSweep(BodyStage::Settled, &loose, false, false) == SweepStep::Keep);
    CHECK(DecideSweep(BodyStage::Settled, &loose, true, true) == SweepStep::AskRest);
    const BodyTrack up{{kBones, {}, 0, BodyPhase::Standing}, kHost, true};
    CHECK(DecideSweep(BodyStage::Settled, &up, true, false) == SweepStep::Forget);

    CHECK(GuestDropsRest(kPlate, false));
    CHECK_FALSE(GuestDropsRest(kPlate, true));
    CHECK_FALSE(GuestDropsRest(kBones, false));
    BodyRead read{Loose()};
    CHECK_FALSE(StaysWatched(kPlate, &read));
    read.awake = true;
    CHECK(StaysWatched(kPlate, &read));
    CHECK_FALSE(StaysWatched(kBones, &read));
    CHECK_FALSE(StaysWatched(kPlate, nullptr));

    CHECK_FALSE(IsGone(kPlate, true, true, nullptr));
    CHECK_FALSE(IsGone(kBones, false, false, &kFallen));
    CHECK_FALSE(IsGone(kBones, false, false, nullptr));
    CHECK(IsGone(kBones, true, false, &kFallen));
    CHECK(IsGone(kBones, false, true, &kFallen));
    CHECK(IsGone(kBones, false, false, &kHand));
}

TEST_CASE("A copy's swing moves nothing here and nothing knocks an object from a hold", "[physics][hand]")
{
    CHECK(SwingPush(false, true, false).push);
    CHECK_FALSE(SwingPush(false, true, false).block);
    CHECK(SwingPush(true, false, false).block);
    CHECK_FALSE(SwingPush(true, false, false).push);
    CHECK(SwingPush(false, true, true).block);
    CHECK_FALSE(SwingPush(false, true, true).push);
    CHECK_FALSE(SwingPush(false, false, false).block);

    CHECK(DecideRagdollRead({}) == RagdollUse::Skip);
    CHECK(DecideRagdollRead({.watched = true}) == RagdollUse::Read);
    CHECK(DecideRagdollRead({.knocked = true}) == RagdollUse::Read);
    CHECK(DecideRagdollRead({.knocked = true, .paired = true}) == RagdollUse::Skip);
    CHECK(DecideRagdollRead({.dead = true}) == RagdollUse::Read);
    CHECK(DecideRagdollRead({.dead = true, .settled = true}) == RagdollUse::ReadAwake);
    CHECK(DecideRagdollRead({.dead = true, .held = true, .settled = true}) == RagdollUse::Read);
}
