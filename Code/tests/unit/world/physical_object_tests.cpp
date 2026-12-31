#include <DirectCall.h>
#include <ObjectAnimationCall.h>
#include <algorithm>
#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <memory>
#include <string>
#include <world/rules/Activation.h>
#include <world/rules/Console.h>
#include <world/rules/NpcMove.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>

using namespace Coop;

TEST_CASE("Only a guest activating an unblocked plant gets a harvest offer", "[objects][world]")
{
    ObjectFacts plant{{0x1200}, 0x800, ObjectKind::Plant};
    const ObjectUse use{{}, {plant.address.form}, ObjectVerb::Activate, {}, plant.base};
    CHECK(DecideUse(use, plant, {}, false, false).step == UseStep::OfferPlant);
    CHECK(DecideUse(use, plant, {}, true, false).step == UseStep::Activate);
    plant.blocked = true;
    CHECK(DecideUse(use, plant, {}, false, false).step == UseStep::Activate);
    plant.state.harvested = true;
    CHECK(DecideUse(use, plant, {}, false, false).step == UseStep::Reject);
}

TEST_CASE("A passage shares the two ends of its swing but travel stays local", "[objects][world][passage]")
{
    ObjectFacts gate{{0x1a704}, 0x60d85, ObjectKind::Passage};
    gate.model = true;
    gate.moving = true;
    for (const bool open : {true, false})
    {
        gate.state.open = open;
        CHECK(Applicable(gate, ChangedFields(0x800000)) == ObjectOpen);
        CHECK((RefreshFields(gate, ObjectLocked) & ObjectOpen) != 0);
        CHECK(DecidePress({gate.address.form, gate.base, gate.kind, false, open}, false) == PressStep::Local);
        const ObjectUse use{{}, {gate.address.form}, ObjectVerb::Activate, {}, gate.base, open};
        CHECK(DecideUse(use, gate, {}, false, false).step == UseStep::Reject);
    }
    CHECK(AccessFields(gate.kind) == ObjectLocked);
    gate.moving = false;
    CHECK((RefreshFields(gate, ObjectLocked) & ObjectOpen) == 0);
    CHECK((RefreshFields(gate, ObjectOpen) & ObjectOpen) != 0);
    gate.recorded = ObjectOpen;
    CHECK((RefreshFields(gate, ObjectLocked) & ObjectOpen) != 0);
}

TEST_CASE("Only a load door opening for a press here keeps its swing", "[objects][world][passage]")
{
    ObjectFacts gate{{0x1a704}, 0x60d85, ObjectKind::Passage};
    gate.model = gate.moving = gate.pressed = gate.state.open = true;
    gate.state.lock = {true, 25};
    const ObjectReport closed{{0x1a704}, 0x60d85, {}, ObjectOpen | ObjectLocked};
    for (const bool snap : {true, false})
        CHECK(PlanObject(gate, closed, closed.fields, snap).apply.fields == ObjectLocked);
    // The host's close of a door it opened still plays.
    gate.pressed = false;
    CHECK((PlanObject(gate, closed, closed.fields, false).apply.fields & ObjectOpen) != 0);
    gate.pressed = true;
    gate.kind = ObjectKind::Door;
    CHECK((PlanObject(gate, closed, closed.fields, true).apply.fields & ObjectOpen) != 0);
    gate.kind = ObjectKind::Passage;
    gate.moving = false;
    CHECK((PlanObject(gate, closed, closed.fields, true).apply.fields & ObjectOpen) != 0);
}

TEST_CASE("Unlocking a moving or open door leaves its opening state alone", "[objects][world]")
{
    ObjectFacts door{{0x1200}, 0x800, ObjectKind::Door};
    door.state.lock = {true, 25};
    const ObjectUse use{{}, {door.address.form}, ObjectVerb::Unlock, {}, door.base, true, 25};
    for (const bool open : {false, true})
    {
        door.state.open = open;
        door.moving = !open;
        const auto plan = DecideUse(use, door, {}, false, false);
        CHECK(plan.step == UseStep::Apply);
        CHECK(plan.edit.fields == ObjectLocked);
        CHECK_FALSE(plan.edit.state.lock.locked);
        CHECK(plan.edit.state.open == open);
        CHECK(plan.capture == ObjectLocked);
    }
}

TEST_CASE("A lid writes only open state and damage also checks for destruction", "[objects][world]")
{
    const ActionId last{9};
    ObjectFacts chest{{0x1200}, 0x800, ObjectKind::Chest};
    chest.state.owner = 55;
    ObjectUse use{{}, {0x1200}, ObjectVerb::Lid};
    use.open = true;
    const auto lid = DecideUse(use, chest, last, false, false);
    auto expected = chest.state;
    expected.open = true;
    CHECK(lid.step == UseStep::Apply);
    CHECK(lid.edit == ObjectReport{use.id, chest.base, last, ObjectOpen, expected});
    CHECK(lid.capture == ObjectOpen);

    use.verb = ObjectVerb::Damage;
    use.health = 25.f;
    chest.state.health = 50.f;
    expected = chest.state;
    expected.health = 25.f;
    const auto wait = DecideUse(use, chest, last, false, false);
    CHECK(wait.step == UseStep::WaitForModel);
    CHECK(wait.edit == ObjectReport{use.id, chest.base, last, ObjectHealth, expected});
    chest.model = true;
    const auto damage = DecideUse(use, chest, last, false, false);
    CHECK(damage.step == UseStep::Apply);
    CHECK(damage.edit == wait.edit);
    CHECK(damage.capture == (ObjectHealth | ObjectFlags));
}

TEST_CASE("Only the verified crosshair call site forwards a physical press", "[objects][activation]")
{
    // 40548 at 0x140751580. 51968 and script calls can name the same player and target.
    std::array<uint8_t, 0x200> pick{};
    constexpr std::array<uint8_t, 5> call{0xe8, 0x1e, 0xfb, 0xb9, 0xff};
    std::copy(call.begin(), call.end(), pick.begin() + 0x10d);
    const auto activate = reinterpret_cast<uintptr_t>(pick.data()) - 0x751580 + 0x2f11b0;
    CHECK(DirectCall::Match(pick.data(), 0x10d, activate) == &pick[0x10d]);
    CHECK_FALSE(DirectCall::Match(pick.data(), 0x10d, activate + 1));
    CHECK_FALSE(DirectCall::Match(nullptr, 0x10d, activate));
    pick[0x10d] = 0xe9;
    CHECK_FALSE(DirectCall::Match(pick.data(), 0x10d, activate));
    // Another E8 to the very same destination, one instruction earlier, must stay native.
    std::copy(call.begin(), call.end(), pick.begin() + 0x108);
    pick[0x109] += 5;
    REQUIRE(DirectCall::Target(&pick[0x108]) == activate);
    CHECK_FALSE(DirectCall::Match(pick.data(), 0x10d, activate));
}

TEST_CASE("A hazard needs an actual creation outside the explosion that places it", "[objects][traps]")
{
    CHECK(SharePlacement(ObjectKind::Hazard, ObjectOrigin::Placed));
    CHECK_FALSE(SharePlacement(ObjectKind::Hazard, ObjectOrigin::Explosion));
    CHECK_FALSE(SharePlacement(ObjectKind::Hazard, ObjectOrigin::Attached));
    CHECK(SharePlacement(ObjectKind::Activator, ObjectOrigin::Attached));
    CHECK_FALSE(SharePlacement(ObjectKind::Activator, ObjectOrigin::Explosion));
    ObjectFacts fire{{0xff001a23, 6}, 99, ObjectKind::Hazard};
    fire.state.pose.cell = 12;
    CHECK(Applicable(fire, UINT32_MAX) == (ObjectFlags | ObjectMove));
    ObjectFacts gem{{0xe6077, 7}, 0x6a0c2, ObjectKind::Item};
    gem.state.pose.cell = 12;
    CHECK(Applicable(gem, UINT32_MAX) == ObjectFlags);
    gem.state.flags.deleted = true;
    CHECK(Applicable(gem, UINT32_MAX) == 0);
    ObjectReport wanted{{fire.address.form, ActionId{8}}, fire.base, {}, ObjectFlags | ObjectOpen | ObjectOwner};
    wanted.state.flags.disabled = true;
    wanted.state.owner = 99;
    wanted.state.open = true;
    CHECK(PlanObject(fire, wanted, wanted.fields, true).apply.fields == ObjectFlags);
}

TEST_CASE("A guest can reconcile independent record bits only after a matching placement",
          "[time][wait][objects][req:features/time:E1]")
{
    ObjectFacts here{{0x123, 19}, 77, ObjectKind::Door};
    const auto fields = ObjectScale | ObjectOwner | ObjectLocked | ObjectOpen | ObjectMove;
    here.state.pose.cell = 0x11;
    ObjectReport wanted{{0x123}, 77, {}, fields | ObjectHealth | ObjectFlags | ObjectGraph, here.state};
    CHECK(RestFields(here, wanted) == fields);
    here.state.pose.position[1] = 2;
    CHECK(RestFields(here, wanted) == 0);
    here.state = wanted.state;
    here.base = 78;
    CHECK(RestFields(here, wanted) == 0);
    here.base = 77;
    wanted.id.birth = ActionId{123};
    CHECK(RestFields(here, wanted) == 0);
}

TEST_CASE("Only a placed item, shop or passage is asked for again instead of kept", "[objects][world]")
{
    ObjectFacts here{{0xa0, 7}, 0xb0, ObjectKind::Item};
    const ObjectReport row{{0xa0}, 0xb0, {}, ObjectFlags};
    CHECK(AsksAgain(here, row, false));
    here.kind = ObjectKind::Passage;
    CHECK(AsksAgain(here, row, true));
    CHECK_FALSE(AsksAgain(here, row, false));
    here.kind = ObjectKind::Lever;
    CHECK_FALSE(AsksAgain(here, row, true));
}

TEST_CASE("Only plain interactions are predicted and the load door never replays", "[objects][world]")
{
    for (const auto kind : {ObjectKind::Door, ObjectKind::Activator, ObjectKind::Lever})
    {
        Activation press{0xa0, 0xb0, kind};
        CHECK(DecidePress(press, false) == PressStep::Predict);
        CHECK(DecidePress(press, true) == PressStep::Order);
        press.blocked = true;
        CHECK(DecidePress(press, false) == PressStep::Order);
        press.locked = true;
        CHECK(DecidePress(press, false) == PressStep::Local);
    }
    for (const auto kind : {ObjectKind::Passage, ObjectKind::Chest, ObjectKind::Other})
        CHECK(DecidePress({0xa0, 0xb0, kind}, false) == PressStep::Local);
    CHECK(DecidePress({0xa0, 0xb0, ObjectKind::Plant}, false) == PressStep::Order);
    Activation item{0xa0, 0xb0, ObjectKind::Item};
    CHECK(DecidePress(item, false) == PressStep::Local);
    item.blocked = true;
    CHECK(DecidePress(item, false) == PressStep::Take);
    CHECK(DecidePress(item, true) == PressStep::Local);
}

TEST_CASE("Cell and reference changes have different meanings for the same flags", "[objects][world]")
{
    CHECK(RecordedFields(true, 2) == CellAccess);
    CHECK(RecordedFields(true, 8) == ObjectOwner);
    CHECK(RecordedFields(false, 2) == ObjectMove);
    CHECK(RecordedFields(false, 8) == ObjectMove);
    CHECK(RecordedFields(false, 0x10000000) == ObjectGraph);
    CHECK(RecordedFields(false, 0x80a01051) ==
          (ObjectFlags | ObjectScale | ObjectOwner | ObjectLocked | ObjectOpen | ObjectHarvest | ObjectHealth));
}

TEST_CASE("Only a placed object's current read may wait for a missing form",
          "[world][objects][arrival][req:general/arriving-later:R1][req:general/once:R1]")
{
    const ActionId rest{17};
    ObjectUse use{{SubjectId{11}, LifeId{2}}, {0x165b3}, ObjectVerb::Refresh};
    CHECK(CanDeferRefresh(use, rest));
    use.seen = rest;
    CHECK(CanDeferRefresh(use, rest));
    CHECK_FALSE(CanDeferRefresh(use, {}));
    CHECK_FALSE(CanDeferRefresh(use, ActionId{18}));
    use.seen = {};
    for (const auto action : {ObjectVerb::Activate, ObjectVerb::Unlock, ObjectVerb::Lid, ObjectVerb::Damage,
                              ObjectVerb::Harvested, ObjectVerb::Refused})
    {
        use.verb = action;
        CHECK_FALSE(CanDeferRefresh(use, rest));
    }
    use.verb = ObjectVerb::Refresh;
    use.id = {0xff000143, ActionId{71}};
    CHECK_FALSE(CanDeferRefresh(use, rest));
    use.id = {};
    CHECK_FALSE(CanDeferRefresh(use, rest));

    CHECK(NextRefreshRead(7, 0) == 8);
    CHECK(NextRefreshRead(8, 1) > 9);
    CHECK(NextRefreshRead(92, 4) == UINT64_MAX);
}

TEST_CASE("A cell load probes only sleeping references beyond its own access record", "[world][objects][arrival]")
{
    const auto sleeping = NextRefreshRead(92, 4);
    CHECK(ProbeOnCellLoad(ObjectOwner, sleeping));
    CHECK(ProbeOnCellLoad(AccessFields(ObjectKind::Passage), sleeping));
    CHECK_FALSE(ProbeOnCellLoad(AccessFields(ObjectKind::Cell), sleeping));
    CHECK_FALSE(ProbeOnCellLoad(ObjectOwner, NextRefreshRead(28, 3)));
}

TEST_CASE("A damage proposal only lowers finite object health", "[objects][destruction]")
{
    CHECK(ProposeDamage(10.f, 0.f));
    CHECK_FALSE(ProposeDamage(10.f, 10.f));
    CHECK_FALSE(ProposeDamage(10.f, -1.f));
    CHECK_FALSE(ProposeDamage(1.f, 10.f));
    CHECK_FALSE(ProposeDamage(10.f, std::numeric_limits<float>::quiet_NaN()));
    CHECK(NextDamage(10.f, 9.9f, 0.f));
    CHECK_FALSE(NextDamage(10.f, 10.f, 0.f));
    CHECK_FALSE(NextDamage(10.f, 0.f, 0.f));
}

TEST_CASE("A restored door uses the end key of the played sequence", "[objects][pose]")
{
    // RuinsWoodDoor01, once at normal speed and once at half speed.
    CHECK(EndKey(2, 1.f, 0.6667f) == 0.6667f);
    CHECK(EndKey(1, 0.5f, 0.6667f) == 0.6667f / 0.5f);
    CHECK(EndKey(2, 2.f, 3.f) == 1.5f);
    CHECK_FALSE(EndKey(0, 1.f, 3.f));
    CHECK_FALSE(EndKey(2, 0.f, 3.f));
    CHECK_FALSE(EndKey(2, std::numeric_limits<float>::quiet_NaN(), 3.f));
}

TEST_CASE("Unloaded webs wait for the current stage and a repair cancels pending damage", "[objects][world]")
{
    ObjectFacts web;
    web.state.health = 10.f;
    ObjectReport wanted;
    wanted.state.health = 0.f;
    const auto next = PlanObject(web, wanted, ObjectHealth, false);
    CHECK(next.wait == ObjectHealth);
    CHECK(next.apply.fields == 0);
    wanted.state.health = 10.f;
    CHECK(PlanObject(web, wanted, ObjectHealth, false).wait == 0);
    CHECK(PlanObject(web, wanted, ObjectHealth, false).apply.fields == 0);
}

TEST_CASE("Only the stepping owner supplies trap contacts and only the host runs their script",
          "[traps][TrapRules][req:general/own-game-first:R3]")
{
    CHECK(ContactStep(true, true, false) == TrapStep::Native);
    CHECK(ContactStep(true, false, false) == TrapStep::Drop);
    CHECK(ContactStep(false, true, false) == TrapStep::Send);
    CHECK(ContactStep(false, false, false) == TrapStep::Drop);
    CHECK(ContactStep(true, false, true) == TrapStep::Native);
    CHECK(HitStep(true, true) == TrapStep::Native);
    CHECK(HitStep(true, false) == TrapStep::Send);
    CHECK(HitStep(false, true) == TrapStep::Drop);
    CHECK(HitStep(false, false) == TrapStep::Drop);
    CHECK(HasTrapVectors(TrapTouch::Start));
    CHECK(HasTrapVectors(TrapTouch::Hit));
    CHECK_FALSE(HasTrapVectors(TrapTouch::Stop));
}

TEST_CASE("Only recorded static state can be dropped at a visitor's save boundary",
          "[world][objects][req:general/arriving-later:R1]")
{
    ObjectReport row{{77}, 22, {}, ObjectScale | ObjectOwner};
    CHECK(SavedObject(row, row.fields));
    CHECK_FALSE(SavedObject(row, ObjectScale));
    row.used = ActionId{9};
    CHECK_FALSE(SavedObject(row, row.fields));
    row.used = {};
    for (const auto field : {ObjectOpen, ObjectGraph, ObjectHealth, ObjectCreate})
    {
        row.fields = field;
        CHECK_FALSE(SavedObject(row, field));
    }
    row.fields = ObjectLocked;
    row.id = {0xff010001, ActionId{11}};
    CHECK_FALSE(SavedObject(row, row.fields));
}

TEST_CASE("A load door or shop can need another form's changes even with a clean local record",
          "[world][objects][req:features/world:E3]")
{
    CHECK(AccessFields(ObjectKind::Passage) == ObjectLocked);
    CHECK(AccessFields(ObjectKind::Cell) == (CellAccess | ObjectOwner));
    CHECK(AccessFields(ObjectKind::Door) == 0);
    CHECK(AccessFields(ObjectKind::Chest) == 0);
}

TEST_CASE("Only compiled world console operations produce bounded numeric guest requests",
          "[world][console][req:features/tools:R6]")
{
    const auto place = ConsoleEdit("PlaceAtMe", " player.placeatme 64b33 2 ", 0x14);
    REQUIRE(place);
    CHECK(place->form == 0x64b33);
    CHECK(place->count == 2);
    CHECK_FALSE(ConsoleEdit("PlaceAtMe", "player.placeatme FF000112 1", 0x14));
    CHECK_FALSE(ConsoleEdit("PlaceAtMe", "player.placeatme 64b33 255", 0x14));
    CHECK_FALSE(ConsoleEdit("PlaceAtMe", "player.placeatme 64b33 1\nenable", 0x14));
    CHECK_FALSE(ConsoleEdit("PlaceAtMe", "placeatme 64b33", 0x1000));
    const auto disable = ConsoleEdit("Disable", "  C2CE8.disable  ", 0xc2ce8);
    REQUIRE(disable);
    CHECK(disable->op == WorldOp::Disable);
    CHECK(disable->form == 0xc2ce8);
    CHECK_FALSE(ConsoleEdit("GetLocked", "getlocked", 0xc2ce8));
    CHECK_FALSE(ConsoleEdit("AddItem", "player.additem f 1", 0x14));
    CHECK_FALSE(ConsoleEdit("Disable", "disable", 0x14));
    CHECK_FALSE(ConsoleEdit("Enable", "enable", 0xff001234));
    CHECK_FALSE(ConsoleEdit("ModPCMiscStat", "modpcmiscstat \"Bribes\" 3", 0));
    CHECK_FALSE(ConsoleEdit("SetStage", "setstage 2ba16 100", 0));
    CHECK_FALSE(ConsoleEdit("TeachWord", "player.teachword 13E22", 0x14));
    CHECK_FALSE(ConsoleEdit("UnlockWord", "player.unlockword 13E22", 0x14));
    auto edit = *place;
    edit.player = {SubjectId{77}, LifeId{1}};
    ActorFacts player{edit.player, PlayerId{2}, true, true};
    REQUIRE(MayEdit(PlayerId{2}, player, edit));
    player.alive = false;
    CHECK_FALSE(MayEdit(PlayerId{2}, player, edit));
    player.alive = true;
    CHECK_FALSE(MayEdit(PlayerId{3}, player, edit));
    ++edit.count;
    edit.player.life = LifeId{2};
    CHECK_FALSE(MayEdit(PlayerId{2}, player, edit));
    edit.player = player.body;
    edit.count = 0;
    CHECK_FALSE(MayEdit(PlayerId{2}, player, edit));
}

TEST_CASE("A placed marker and a free host NPC are required for a guest script move",
          "[world][scripts][req:general/same-on-every-game:R4]")
{
    const ActorFacts player{{SubjectId{21}, LifeId{3}}, PlayerId{7}, true, true};
    ActorFacts horse{{SubjectId{43}, LifeId{1}}, PlayerId{5}, false, true};
    NpcMove move{player.body, horse.body, 0x1c001, {1, -2, 3}, true};
    REQUIRE(MayMoveNpc(player.owner, player, horse, move));
    CHECK_FALSE(MayMoveNpc(horse.owner, player, horse, move));
    horse.use = Claim{Role::Ridden, ActionId{27}};
    CHECK_FALSE(MayMoveNpc(player.owner, player, horse, move));
    horse.use.reset();
    move.marker = 0xff000001;
    CHECK_FALSE(MayMoveNpc(player.owner, player, horse, move));
    move.marker = 0x14;
    CHECK_FALSE(MayMoveNpc(player.owner, player, horse, move));
    move.target = player.body;
    CHECK_FALSE(MayMoveNpc(player.owner, player, horse, move));
    move.marker = 0;
    CHECK(MayMoveNpc(player.owner, player, horse, move));
    move.target = horse.body;
    CHECK_FALSE(MayMoveNpc(player.owner, player, horse, move));
    move.target = {};
    move.marker = 0x1c001;
    move.offset[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(MayMoveNpc(player.owner, player, horse, move));
}

TEST_CASE("A latent object animation copies its name before the engine call can pop its stack frame",
          "[objects][world][scripts]")
{
    struct FakeFixedString
    {
        const char* data{};
        [[nodiscard]] const char* AsAscii() const { return data; }
    };

    SECTION("a stack frame zeroed by Stack::PopFrame during Real still reports the animation")
    {
        // Matches 104481 (0x14149E60C): non-head StackFrame is zeroed in place when ReturnFromLatent runs inline.
        FakeFixedString frameSlot{"Play01"};
        std::string reported;
        const bool ok = RunScriptAnimation(
            &frameSlot,
            [&] {
                frameSlot.data = nullptr;
                return true;
            },
            [&](std::string_view aName) { reported = aName; });
        CHECK(ok);
        CHECK(reported == "Play01");
    }

    SECTION("a stack page freed by Stack::PopFrame during Real is never read afterwards")
    {
        // Matches 104481 (0x14149E5E8): head StackFrame page is deallocated when ReturnFromLatent runs inline.
        auto page = std::make_unique<FakeFixedString>(FakeFixedString{"Trigger01"});
        const FakeFixedString* arg = page.get();
        std::string reported;
        const bool ok = RunScriptAnimation(
            arg,
            [&] {
                page.reset();
                return true;
            },
            [&](std::string_view aName) { reported = aName; });
        CHECK(ok);
        CHECK(reported == "Trigger01");
    }

    SECTION("failed, null or empty calls do not report an animation")
    {
        const FakeFixedString frameSlot{"Play01"};
        int calls = 0;
        CHECK_FALSE(RunScriptAnimation(&frameSlot, [] { return false; }, [&](std::string_view) { ++calls; }));
        CHECK(RunScriptAnimation(static_cast<const FakeFixedString*>(nullptr), [] { return true; },
                                 [&](std::string_view) { ++calls; }));
        const FakeFixedString empty{""};
        CHECK(RunScriptAnimation(&empty, [] { return true; }, [&](std::string_view) { ++calls; }));
        CHECK(calls == 0);
    }
}
