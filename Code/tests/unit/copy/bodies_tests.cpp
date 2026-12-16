#include <catch2/catch.hpp>
#include <copy/rules/Attributes.h>
#include <movement/rules/Display.h>
#include <movement/rules/Overlap.h>
using namespace Coop;

namespace
{
constexpr ItemId kBow{7}, kTorch{8}, kHelm{9}, kBoots{10};
constexpr ActorLife kFollower{SubjectId{50}, LifeId{2}};
} // namespace

TEST_CASE("Half-made faces and generated bases are never reported", "[copy-bodies]")
{
    CHECK(CanReportPlayer(true, false));
    CHECK_FALSE(CanReportPlayer(true, true));
    CHECK_FALSE(CanReportPlayer(false, false));
    CHECK(CanReportLooks({.base = 40, .race = 3}));
    CHECK_FALSE(CanReportLooks({.base = 0, .race = 3}));
    CHECK_FALSE(CanReportLooks({.base = 0xff000001, .race = 3}));
    CHECK_FALSE(CanReportLooks({.base = 40}));
    // A hidden guest is not a threat the host's stealth meter should show.
    CHECK_FALSE(ShowsOnStealthMeter(CopyKind::Player));
    CHECK(ShowsOnStealthMeter(CopyKind::Created));
}

TEST_CASE("Only the host's own NPC starts a new life by standing up", "[copy-bodies][population]")
{
    const RevivalSeen raised{.wasDead = true, .mode = ActorMode::Local};
    CHECK(StartsNewLife(raised));
    auto seen = raised;
    seen.wasDead = false;
    CHECK_FALSE(StartsNewLife(seen));
    seen = raised;
    seen.dead = true;
    CHECK_FALSE(StartsNewLife(seen));
    seen = raised;
    seen.player = true;
    CHECK_FALSE(StartsNewLife(seen));
    seen = raised;
    seen.mode = ActorMode::Copy;
    CHECK_FALSE(StartsNewLife(seen));
}

TEST_CASE("A quest NPC leaves its last place behind and a guest's reference follows it", "[copy-bodies][departure]")
{
    const Location road{SubjectId{3}, 10, 20, 30};
    CHECK(DepartureOf({.questRole = true, .place = road}).place == road);
    CHECK(DepartureOf({.questRole = false, .place = road}) == NpcDeparture{});
    CHECK(DepartureOf({.disabled = true, .questRole = true, .place = road}) == NpcDeparture{.disabled = true});

    const DepartedCopy placed{.persistent = true};
    const NpcDeparture moved{false, road}, gone{.disabled = true};
    CHECK(DecideLeave(placed, moved) == LeaveStep::Move);
    CHECK(DecideLeave(placed, gone) == LeaveStep::Disable);
    CHECK(DecideLeave(placed, {}) == LeaveStep::Stay);
    CHECK(DecideLeave({}, moved) == LeaveStep::Stay);
    CHECK(DecideLeave({.persistent = true, .loading = true}, moved) == LeaveStep::Stay);
    CHECK(DecideLeave({.disabled = true}, gone) == LeaveStep::Stay);
    CHECK(DecideLeave({.temporary = true}, gone) == LeaveStep::Stay);
    CHECK(DecideLeave({.player = true, .persistent = true}, moved) == LeaveStep::Stay);

    CHECK_FALSE(AwayFrom(true, {{}, 10, 20, 93}, road));
    CHECK(AwayFrom(true, {{}, 10, 20, 94}, road));
    CHECK(AwayFrom(false, {{}, 10, 20, 30}, road));
}

TEST_CASE("A placed body is given back and a spawned one removed once the world settles", "[copy-bodies][lifetime]")
{
    const auto placed = DecideRetirement(CopyKind::Placed, CopyCleanup::Leave);
    CHECK(placed.release);
    CHECK_FALSE(placed.remove);
    for (const auto kind : {CopyKind::Player, CopyKind::Created})
    {
        const auto left = DecideRetirement(kind, CopyCleanup::Leave);
        CHECK(left.release);
        CHECK(left.remove);
        CHECK_FALSE(left.defer);
        const auto survivor = DecideRetirement(kind, CopyCleanup::RetireSurvivors);
        CHECK_FALSE(survivor.release);
        CHECK(survivor.remove);
        CHECK_FALSE(survivor.defer);
        CHECK(DecideRetirement(kind, CopyCleanup::AfterLoad).defer);
    }
    const auto loading = DecideRetirement(CopyKind::Placed, CopyCleanup::AfterLoad);
    CHECK_FALSE(loading.release);
    CHECK_FALSE(loading.remove);
    CHECK_FALSE(loading.defer);
}

TEST_CASE("A copy kneels and stands with its owner but never out of a local death", "[copy-bodies][death]")
{
    ActorCondition state;
    state.sneaking = true;
    state.down = 8;
    CHECK_FALSE(RestorePosture(1, state));
    CHECK_FALSE(RestorePosture(2, state));
    for (const uint8_t life : {0, 7, 8})
    {
        const auto posture = RestorePosture(life, state);
        REQUIRE(posture);
        CHECK(posture->sneaking);
        CHECK(posture->life == 8);
    }
    // A reanimated body (4) keeps its own life state.
    REQUIRE(RestorePosture(4, state));
    CHECK_FALSE(RestorePosture(4, state)->life);
    state.dead = true;
    CHECK_FALSE(RestorePosture(0, state)->life);
    state.dead = false;
    state.down = 3;
    CHECK_FALSE(RestorePosture(0, state)->life);
}

TEST_CASE("A native value write is reported by its owner and put right on a copy", "[copy-bodies][values]")
{
    const auto& npc = SharedValues(false);
    const ValueSeen mine{.value = 30, .mode = ActorMode::Local},
        copy{.value = 30, .copy = true, .mode = ActorMode::Copy};
    CHECK(DecideValueUse(mine, npc) == ValueUse::Report);
    CHECK(DecideValueUse(copy, npc) == ValueUse::Reconcile);
    auto seen = mine;
    seen.mode = ActorMode::Hidden;
    CHECK(DecideValueUse(seen, npc) == ValueUse::Ignore);
    seen = copy;
    seen.writing = true;
    CHECK(DecideValueUse(seen, npc) == ValueUse::Ignore);
    // Health belongs to the record. Invisibility is shown separately, and 164 is no value.
    seen = copy;
    seen.value = 24;
    CHECK(DecideValueUse(seen, npc) == ValueUse::Rebuild);
    seen = mine;
    seen.value = 24;
    CHECK(DecideValueUse(seen, npc) == ValueUse::Ignore);
    for (const auto value : {54u, 164u})
    {
        seen.value = value;
        CHECK(DecideValueUse(seen, npc) == ValueUse::Ignore);
    }
    seen.value = 6;
    CHECK(DecideValueUse(seen, npc) == ValueUse::Report);
    CHECK(DecideValueUse(seen, SharedValues(true)) == ValueUse::Ignore);
}

TEST_CASE("A copy takes off what its owner lacks and puts on only what is worn", "[copy-bodies][equipment]")
{
    const std::vector<Garment> worn{{kHelm, 1, true}}, wanted{{kBoots, 1, true}, {kTorch, 1, false}};
    const auto change = DecideOutfit(worn, wanted);
    CHECK(change.off == std::vector{kHelm});
    CHECK(change.on == std::vector{kBoots});
    const auto same = DecideOutfit(worn, worn);
    CHECK(same.off.empty());
    CHECK(same.on.empty());
}

TEST_CASE("A two-hander goes in before the hand that may push it out", "[copy-bodies][equipment]")
{
    const Hands bow{.left = kBow, .right = kBow, .both = true};
    CHECK(PrepareHands(true, bow) == GripStart::Wait);
    CHECK(PrepareHands(false, bow) == GripStart::SelectVoiceThenRead);
    CHECK(DecideGrip({.twoHander = true}, bow) == GripStep::Both);
    CHECK(DecideGrip({.twoHander = true, .held = bow}, bow) == GripStep::Keep);
    const Hands afterVoice{.right = kBow, .voice = 5};
    CHECK(DecideGrip({.twoHander = true, .held = afterVoice}, bow) == GripStep::Both);
    CHECK(PrepareHands(true, afterVoice) == GripStart::Wait);
    CHECK(PrepareHands(false, afterVoice) == GripStart::SelectVoice);
    CHECK(DecideGrip({}, bow) == GripStep::Keep);
    CHECK(DecideGrip({}, {.right = kBow}) == GripStep::Each);
    CHECK(HandOrder(true) == std::array{Hand::Right, Hand::Left});
    CHECK(HandOrder(false) == std::array{Hand::Left, Hand::Right});

    const Hands held{.right = kBow, .leftSpell = 5}, wanted{.left = kTorch, .right = kBow};
    CHECK_FALSE(DecideHandWrite(Hand::Right, held, wanted));
    const auto left = DecideHandWrite(Hand::Left, held, wanted);
    REQUIRE(left);
    CHECK(left->oldItem == ItemId{});
    CHECK(left->newItem == kTorch);
    CHECK(left->oldSpell == 5);
    CHECK(left->newSpell == 0);
    CHECK(left->count == 1);
    // The same sword in each hand needs two of them.
    const auto pair = DecideHandWrite(Hand::Left, {.right = kHelm}, {.left = kHelm, .right = kHelm});
    REQUIRE(pair);
    CHECK(pair->count == 2);
}

TEST_CASE("A copy walks to its goal unless the pair or a missing body decides", "[copy-bodies][movement]")
{
    const StepSeen walking{.goal = true, .sameCell = true, .controller = true};
    CHECK(DecideMoveStep(walking, .1f) == MoveStep::Walk);
    CHECK(DecideMoveStep(walking, 0) == MoveStep::Hold);
    auto seen = walking;
    seen.controller = false;
    CHECK(DecideMoveStep(seen, .1f) == MoveStep::Place);
    seen.sameCell = false;
    CHECK(DecideMoveStep(seen, .1f) == MoveStep::Hold);
    CHECK(DecideMoveStep({}, .1f) == MoveStep::Hold);
    CHECK(DecideMoveStep({.paired = true}, .1f) == MoveStep::Native);

    CHECK(CanCorrectHeight({.sameCell = true}));
    CHECK_FALSE(CanCorrectHeight({}));
    CHECK_FALSE(CanCorrectHeight({.sameCell = true, .knocked = true}));
    CHECK_FALSE(CanCorrectHeight({.sameCell = true, .seated = true}));
    CHECK_FALSE(CanCorrectHeight({.sameCell = true, .paired = true}));
    CHECK_FALSE(CanCorrectHeight({.sameCell = true, .dead = true}));
}

TEST_CASE("Only another player's corpse follows its owner to a new cell", "[copy-bodies][movement][death]")
{
    const Location grave{SubjectId{3}, 1, 2, 3};
    CHECK(DecideFallenMove({SubjectId{4}, CopyKind::Player, false}, grave) == FallenStep::Follow);
    CHECK(DecideFallenMove({SubjectId{4}, CopyKind::Placed, false}, grave) == FallenStep::Wait);
    CHECK(DecideFallenMove({SubjectId{4}, CopyKind::Player, true}, grave) == FallenStep::Follow);
    CHECK(DecideFallenMove({SubjectId{4}, CopyKind::Placed, true}, grave) == FallenStep::Wait);
    CHECK(DecideFallenMove({SubjectId{4}, {}, true}, grave) == FallenStep::Wait);
    CHECK(DecideFallenMove({SubjectId{3}, {}, true}, grave) == FallenStep::Shift);
    CHECK(DecideFallenMove({SubjectId{3}, CopyKind::Player, false}, grave) == FallenStep::Wait);
}

TEST_CASE("Players and tracked followers share an arrival spot on every trip", "[copy-bodies][arrival-overlap]")
{
    CHECK(OverlapsOnArrival(CopyKind::Player, kFollower, nullptr));
    CHECK(OverlapsOnArrival(CopyKind::Placed, kFollower, &kFollower));
    CHECK_FALSE(OverlapsOnArrival(CopyKind::Placed, kFollower, nullptr));
    const ActorLife earlier{kFollower.actor, LifeId{1}};
    CHECK_FALSE(OverlapsOnArrival(CopyKind::Placed, kFollower, &earlier));
    CHECK(StartsOverlap(true, false, false));
    CHECK(StartsOverlap(true, true, true));
    CHECK_FALSE(StartsOverlap(true, true, false));
    CHECK_FALSE(StartsOverlap(false, false, true));
}

TEST_CASE("A mounted rider never passes through the horse whose group it shares", "[copy-bodies][arrival-overlap]")
{
    constexpr Location inn{SubjectId{1}, 10, 20, 30};
    constexpr ActorLife horse{SubjectId{4}, LifeId{2}};
    PlayerCapsules players{{0, {inn, 18, 11}}, {1, {inn, 18, 22}}};
    const RiderContact landing[]{{1, horse, {inn, 39, 44}}};
    CHECK(DecideOverlaps({}, players, 0, landing).Contains(22, 44));
    CHECK(DecideOverlaps({}, players, 1).Contains(11, 22));
    players.at(1).mounted = true;
    const auto riding = DecideOverlaps({}, players, 1, landing);
    CHECK(riding.groups.empty());
    CHECK(riding.landings.empty());
    CHECK(riding.spots.size() == 1);
}
