#include <Messages/ObjectMessages.h>
#include <copy/rules/Population.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/Party.h>
#include <fake/RideGames.h>
#include <fake/SaveGames.h>
#include <game/GameInput.h>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/ostream_sink.h>
#include <sstream>
#include <variant>
#include <world/rules/Console.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t door = 0x1a6f5, inside = 0x16607, lever = 0xaa8c3, plant = 0xec85c, web = 0x1fc43;
constexpr ActorLife thirdLife{SubjectId{0x300000003}, LifeId{14}};

struct ObjectGames
{
    FakeInventory a, b, c;
    FakeWorld home, away, late;
    FixtureGame host{world, ana, ana, first, {.inventory = a, .objects = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .objects = &away}};
    Game third{world, cy, ana, thirdLife, {.inventory = c, .objects = &late}};
    uint64_t now{};
    bool three{};

    explicit ObjectGames(bool aStart = true)
    {
        for (auto* port : {&home, &away, &late})
        {
            port->Put(lever, ObjectKind::Lever);
            port->Put(door, ObjectKind::Door);
            port->Put(inside, ObjectKind::Passage).state.lock = {true, 25};
            port->Put(plant, ObjectKind::Plant);
            port->Put(web, ObjectKind::Other).state.health = 10.f;
        }
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        if (aStart)
            Frame();
    }

    void Join()
    {
        REQUIRE(host.Join(cy, {thirdLife}));
        three = true;
        Frame();
    }

    void Send(Game& aFrom, PlayerId aPlayer)
    {
        for (auto& packet : aFrom.Outgoing())
        {
            const auto& target = packet.destination == ana ? host : packet.destination == ben ? guest : third;
            target.Bind(aPlayer).Receive(std::move(packet.bytes));
        }
    }

    void Frame(int aCount = 8)
    {
        for (int i = 0; i < aCount; ++i)
        {
            guest.UpdateAt(++now);
            Send(guest, ben);
            if (three)
            {
                third.UpdateAt(now);
                Send(third, cy);
            }
            host.UpdateAt(now);
            host.BetweenFrames();
            Send(host, ana);
            guest.BetweenFrames();
            if (three)
                third.BetweenFrames();
        }
    }
};
} // namespace

TEST_CASE_METHOD(ObjectGames, "The host orders competing pulls and plays each lever only once",
                 "[objects][world][req:general/own-game-first:R4]")
{
    Join();
    CHECK(away.Press(guest, lever) == PressStep::Predict);
    CHECK(away.clips.size() == 1);
    guest.UpdateAt(now);
    Send(guest, ben);
    CHECK(home.Press(host, lever) == PressStep::Order);
    Frame();
    REQUIRE(home.activations == std::vector<ActorLife>{second});
    CHECK(home.clips.size() == 1);
    CHECK(away.clips.size() == 1);
    CHECK(late.clips == home.clips);
    CHECK(late.activations.empty());

    CHECK(home.Press(host, lever) == PressStep::Order);
    Frame();
    CHECK(home.activations == std::vector<ActorLife>{second, first});
    CHECK(away.clips.size() == 2);
    CHECK(late.clips.size() == 2);
}

TEST_CASE_METHOD(ObjectGames, "Scripted activations naming the player can chain while the host player is dead",
                 "[objects][activation][world][req:party/who-the-player-is:R2][req:features/world:E1]")
{
    host.SetPlayer(ana, {first, false});
    Frame();
    REQUIRE(away.Press(guest, lever) == PressStep::Predict);
    Frame();
    REQUIRE(home.activations == std::vector<ActorLife>{second});
    // The script calls 19796 directly with the player. It can turn the same door twice in one frame.
    constexpr uint32_t gate = 0x17777;
    home.Put(gate, ObjectKind::Door);
    away.Put(gate, ObjectKind::Door);
    for (const auto form : {door, door, gate})
    {
        REQUIRE(home.Activate(home.At(form).address, first, true).activated);
        host.Objects().Inputs()->Changed(form, ObjectOpen);
    }
    CHECK(home.activations == std::vector<ActorLife>{second, first, first, first});
    Frame();
    CHECK_FALSE(away.At(door).state.open);
    CHECK(away.At(gate).state.open);
    CHECK(home.activations.size() == 4);
}

TEST_CASE_METHOD(ObjectGames, "Two guests predict the same lever but each sees only one pull",
                 "[objects][world][req:general/once:R2]")
{
    Join();
    REQUIRE(away.Press(guest, lever) == PressStep::Predict);
    REQUIRE(late.Press(third, lever) == PressStep::Predict);
    Frame();
    CHECK(home.activations == std::vector<ActorLife>{second});
    CHECK(away.clips.size() == 1);
    CHECK(late.clips.size() == 1);
    host.Objects().Inputs()->Animate(lever, "Return");
    Frame();
    CHECK(away.clips.back() == "Return");
    CHECK(late.clips.back() == "Return");
    CHECK(home.Press(host, lever) == PressStep::Order);
    Frame();
    CHECK(away.clips.size() == 3);
    CHECK(late.clips.size() == 3);
}

TEST_CASE_METHOD(ObjectGames, "A predicted door opens once and a load door stays with travel",
                 "[objects][world][travel][req:general/own-game-first:R1][req:features/travel:R1]")
{
    CHECK(away.Press(guest, door) == PressStep::Predict);
    CHECK(away.At(door).state.open);
    Frame();
    CHECK(home.At(door).state.open);
    CHECK(away.opens == 1);
    CHECK(home.Press(host, door) == PressStep::Order);
    Frame();
    CHECK_FALSE(away.At(door).state.open);
    CHECK(away.opens == 2);

    away.At(door).kind = home.At(door).kind = ObjectKind::Passage;
    CHECK(away.Press(guest, door) == PressStep::Local);
    const auto before = away.ReadPress(inside);
    away.At(inside).state.lock.locked = false;
    guest.Objects().Inputs()->FinishLocal(before, away.ReadPress(inside));
    Frame();
    CHECK_FALSE(home.At(inside).state.lock.locked);
    CHECK(home.activations.size() == 2);
    Join();
    CHECK(late.At(inside).state.lock == ObjectLock{false, 25});
    CHECK(late.activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "A load door the guest is opening is not shut by the host's",
                 "[objects][world][passage][req:general/own-game-first:R4]")
{
    for (auto* port : {&home, &away})
        port->At(inside).state.lock = {};
    // 14287 on the opening door drops its activator, and the player never travels.
    auto& pressed = away.At(inside);
    pressed.recorded = ObjectOpen;
    pressed.state.open = true;
    pressed.moving = pressed.pressed = true;
    guest.Objects().Appeared(inside);
    Frame();
    CHECK(pressed.state.open);

    // The host's own door shuts behind its player as they arrive.
    host.Objects().Inputs()->Changed(inside, ObjectOpen);
    Frame();
    CHECK(pressed.state.open);
    CHECK(away.opens == 0);

    // Left open with nobody going through, it takes the host's state.
    pressed.moving = pressed.pressed = false;
    guest.Objects().Appeared(inside);
    Frame();
    CHECK_FALSE(pressed.state.open);
}

TEST_CASE_METHOD(ObjectGames, "An NPC's load door swings on both games without moving a copy through it",
                 "[objects][world][passage][req:general/same-on-every-game:R2][req:features/world:E1]")
{
    for (auto* port : {&home, &away, &late})
        port->At(inside).state.lock = {};
    // 17922 opens before moving the NPC. A rejoining game loads the door with its original model.
    auto& source = home.At(inside);
    source.recorded = ObjectOpen;
    source.state.open = true;
    source.moving = true;
    host.Objects().Inputs()->Changed(inside, ObjectOpen);
    Frame();
    CHECK(away.At(inside).state.open);
    CHECK(away.opens == 1);
    CHECK(away.snaps == 0);
    late.attached = {inside};
    Join();
    CHECK(late.At(inside).state.open);
    CHECK(late.snaps > 0);

    source.recorded = 0;
    source.state.open = false;
    host.Objects().Inputs()->Changed(inside, ObjectOpen);
    Frame();
    CHECK_FALSE(away.At(inside).state.open);
    CHECK_FALSE(late.At(inside).state.open);
    CHECK(away.opens == 2);
    CHECK(late.opens == late.snaps + 1);
    CHECK(home.edits == 0);
    for (const auto* port : {&home, &away, &late})
        CHECK(port->activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "A load door saved mid-swing gets the host's closed pose on arrival",
                 "[objects][world][passage][arrival][req:general/arriving-later:R1]")
{
    // Whiterun 1A704. The guest reads closed but still has the open change and a different door angle.
    late.attached = {inside};
    late.At(inside).recorded = ObjectOpen;
    Join();
    CHECK(late.snaps == 1);
    CHECK_FALSE(late.At(inside).state.open);
    CHECK(late.activations.empty());
    CHECK(home.edits == 0);
}

TEST_CASE_METHOD(ObjectGames, "A clean load door's access refresh leaves its animation alone",
                 "[objects][world][passage][arrival][req:features/world:E3]")
{
    late.attached = {inside};
    home.At(inside).state.lock = {};
    Join();
    CHECK_FALSE(late.At(inside).state.lock.locked);
    CHECK(late.opens == 0);
    CHECK(late.activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "A key or successful pick shares the resulting open state without another press",
                 "[objects][activation][world][req:features/world:E3][req:general/same-on-every-game:R2]")
{
    for (const auto kind : {ObjectKind::Door, ObjectKind::Chest})
    {
        const auto form = kind == ObjectKind::Door ? door : inside;
        for (auto* port : {&home, &away})
            port->Put(form, kind).state.lock = {true, 25};
        REQUIRE(away.Press(guest, form) == PressStep::Local);
        const auto before = away.ReadPress(form);
        guest.Objects().Inputs()->FinishLocal(before, before); // Only opened the lockpicking menu.
        Frame();
        REQUIRE(home.At(form).state.lock.locked);
        away.At(form).state.lock.locked = false;
        away.At(form).state.open = true;
        guest.Objects().Inputs()->FinishLocal(before, away.ReadPress(form));
        Frame();
        CHECK_FALSE(home.At(form).state.lock.locked);
        CHECK(home.At(form).state.open);
        CHECK(away.At(form).state.open);
        CHECK(home.activations.empty());
    }
}

TEST_CASE_METHOD(ObjectGames, "An unchanged native refusal corrects a guest's predicted door",
                 "[objects][world][req:general/own-game-first:R4]")
{
    REQUIRE(home.Press(host, door) == PressStep::Order);
    Frame();
    REQUIRE(away.At(door).state.open);
    home.refuse = true;
    REQUIRE(away.Press(guest, door) == PressStep::Predict);
    REQUIRE_FALSE(away.At(door).state.open);
    Frame();
    CHECK(home.At(door).state.open);
    CHECK(away.At(door).state.open);
}

// A soul gem's script (trapSoulGemController) disables the gem it gives to the player and enables it at a reset.
TEST_CASE_METHOD(ObjectGames, "A placed item the host's script disables is gone from every game until it is enabled",
                 "[objects][loose][req:features/items:R2][req:general/same-on-every-game:R1]")
{
    constexpr uint32_t gem = 0xe6077;
    for (auto* port : {&home, &away, &late})
        port->Put(gem, ObjectKind::Item);
    const auto disables = [&](bool aDisabled) {
        home.At(gem).state.flags.disabled = aDisabled;
        host.Objects().Inputs()->Changed(gem, ObjectFlags);
        Frame();
    };
    SECTION("And comes back")
    {
        disables(true);
        CHECK(away.At(gem).state.flags.disabled);
        Join();
        CHECK(late.At(gem).state.flags.disabled);
        disables(false);
        CHECK_FALSE(away.At(gem).state.flags.disabled);
        CHECK_FALSE(late.At(gem).state.flags.disabled);
    }
    SECTION("While the guest's cell is not loaded")
    {
        const auto unloaded = away.objects.extract(gem);
        disables(true);
        away.objects[gem] = unloaded.mapped();
        guest.Objects().CellLoaded(); // A plain item raises no event of its own.
        Frame();
        CHECK(away.At(gem).state.flags.disabled);
    }
    SECTION("A deleted one leaves by its own record")
    {
        home.At(gem).state.flags.deleted = true;
        disables(true);
        CHECK_FALSE(away.At(gem).state.flags.disabled);
        CHECK_FALSE(away.At(gem).state.flags.deleted);
    }
}

TEST_CASE_METHOD(ObjectGames, "A taken item's old flag is never told again",
                 "[objects][loose][req:features/items:R2][req:general/once:R1]")
{
    constexpr uint32_t gem = 0xe6077;
    for (auto* port : {&home, &away, &late})
        port->Put(gem, ObjectKind::Item);
    const auto turns = [&](ObjectStatus aFlags) {
        home.At(gem).state.flags = aFlags;
        host.Objects().Inputs()->Changed(gem, ObjectFlags);
        Frame();
    };
    turns({.disabled = true});
    turns({});
    REQUIRE_FALSE(away.At(gem).state.flags.disabled);
    // 40533 deletes what it takes and leaves the disabled flag alone.
    turns({.deleted = true});
    // Our own removal also disables. A cell reset (19286) clears only the deleted flag.
    away.At(gem).state.flags = late.At(gem).state.flags = {.disabled = true};
    SECTION("To a player who joins")
    {
        Join();
        CHECK(late.At(gem).state.flags.disabled);
    }
    SECTION("As a guest's cell attaches again")
    {
        away.At(gem).recorded = ObjectFlags;
        guest.Objects().Appeared(gem);
        Frame();
        CHECK(away.At(gem).state.flags.disabled);
    }
    SECTION("Until the host's own reset brings it back")
    {
        turns({});
        CHECK_FALSE(away.At(gem).state.flags.disabled);
        Join();
        CHECK_FALSE(late.At(gem).state.flags.disabled);
    }
}

TEST_CASE_METHOD(ObjectGames, "A guest's press and grab of an item reach the host's script",
                 "[objects][loose][req:party/who-the-player-is:R1][req:general/once:R1]")
{
    constexpr uint32_t form = 0xe607b;
    constexpr SubjectId gem{form};
    for (auto* port : {&home, &away})
        port->Put(form, ObjectKind::Item).base = static_cast<uint32_t>(mug);
    for (auto* bag : {&a, &b})
    {
        bag->objects[gem] = true;
        bag->stacks[gem] = {plainMug, 1};
    }
    SECTION("A blocked item's script answers the guest's press")
    {
        home.At(form).blocked = true;
        a.blocked.insert(gem);
        for (int press = 0; press < 2; ++press)
        {
            REQUIRE(guest.Items().PickUp(gem));
            Frame();
        }
        CHECK(home.activations == std::vector<ActorLife>{second, second});
        CHECK(a.objects.at(gem));
        CHECK(b.bag[plainMug] == 0);
    }
    SECTION("The host's own script already ran before its pickup")
    {
        home.At(form).blocked = true;
        a.blocked.insert(gem);
        REQUIRE(host.Items().PickUp(gem));
        Frame();
        CHECK(home.activations.empty());
        CHECK(a.bag[plainMug] == 1);
    }
    SECTION("An open item is taken")
    {
        REQUIRE(guest.Items().PickUp(gem));
        Frame();
        CHECK(home.activations.empty());
        CHECK(b.bag[plainMug] == 1);
    }
    SECTION("The guest's grab is told once")
    {
        REQUIRE(b.TryGrab(gem));
        guest.Items().Grabbed(gem);
        guest.BetweenFrames();
        Frame();
        CHECK(a.grabs == std::vector{gem});
        CHECK(b.grabs.empty());
    }
    SECTION("A grab Skyrim drops at once is told too")
    {
        guest.Items().Grabbed(gem); // Its body is keyframed: nothing stays in the hand.
        guest.BetweenFrames();
        Frame();
        CHECK(a.grabs == std::vector{gem});
        CHECK_FALSE(b.held);
    }
    SECTION("Skyrim told of the host's own grab")
    {
        REQUIRE(a.TryGrab(gem));
        host.Items().Grabbed(gem);
        host.BetweenFrames();
        Frame();
        REQUIRE(host.Items().Status()->objects.at(gem).grip);
        CHECK(a.grabs.empty());
        CHECK(b.grabs.empty());
    }
}

TEST_CASE_METHOD(ObjectGames, "A player opens its own chest while the other games see the lid",
                 "[objects][world][holders][req:features/world:E14][req:general/same-on-every-game:R2]")
{
    away.At(door).kind = home.At(door).kind = ObjectKind::Chest;
    CHECK(away.Press(guest, door) == PressStep::Local);
    guest.Objects().Inputs()->Lid(door, true);
    Frame();
    CHECK(home.At(door).state.open);
    CHECK(home.activations.empty());
    away.At(door).state.open = false;
    guest.Objects().Inputs()->Changed(door, ObjectOpen);
    Frame();
    CHECK_FALSE(home.At(door).state.open);
    guest.Objects().Inputs()->Lid(door, true);
    Frame();
    CHECK(home.At(door).state.open);
    home.At(door).model = false;
    home.At(door).state.flags.disabled = true;
    home.At(door).state.open = false;
    host.Objects().Inputs()->Changed(door, ObjectFlags | ObjectOpen);
    Frame();
    CHECK(away.At(door).state.flags.disabled);
    CHECK_FALSE(away.At(door).state.open);
    home.At(door).state.flags.disabled = false;
    host.Objects().Inputs()->Changed(door, ObjectFlags);
    Frame();
    away.At(door).model = true;
    guest.Objects().Appeared(door);
    Frame();
    CHECK(away.snaps == 1);
    CHECK_FALSE(away.At(door).state.open);
    CHECK_FALSE(home.At(door).state.open);
    CHECK_FALSE(away.At(door).state.flags.disabled);
}

TEST_CASE_METHOD(ObjectGames, "Only the winning player harvests and the host can reset the plant",
                 "[objects][world][req:general/once:R1]")
{
    CHECK(away.Press(guest, plant) == PressStep::Order);
    guest.UpdateAt(now);
    Send(guest, ben);
    CHECK(home.Press(host, plant) == PressStep::Order);
    Frame();
    CHECK(home.picks == 0);
    CHECK(away.picks == 1);
    CHECK(home.At(plant).state.harvested);
    CHECK(home.events == std::vector<ActorLife>{second});
    Join();
    CHECK(late.At(plant).state.harvested);
    CHECK(late.picks == 0);
    home.At(plant).state.harvested = false;
    host.Objects().Inputs()->Changed(plant, ObjectHarvest);
    Frame();
    CHECK_FALSE(away.At(plant).state.harvested);
    CHECK(home.Press(host, plant) == PressStep::Order);
    Frame();
    CHECK(home.picks == 1);
    CHECK(away.picks == 1);
    CHECK(late.At(plant).state.harvested);
    CHECK(away.At(plant).state.harvested);
}

TEST_CASE_METHOD(ObjectGames, "A delayed grant cannot make a second harvest available",
                 "[objects][world][req:general/once:R1]")
{
    REQUIRE(away.Press(guest, plant) == PressStep::Order);
    Frame(1);
    REQUIRE(host.CountObjects().pendingGrants == 1);
    now += 30000;
    host.UpdateAt(now);
    host.BetweenFrames();
    REQUIRE(home.Press(host, plant) == PressStep::Order);
    Frame();
    CHECK(home.picks == 0);
    CHECK(away.picks == 1);
    CHECK(home.events == std::vector<ActorLife>{second});
    CHECK(host.CountObjects().pendingGrants == 0);
}

TEST_CASE_METHOD(ObjectGames, "An unsuccessful harvest never consumes the host plant",
                 "[objects][world][req:general/once:R4]")
{
    away.refuse = true;
    CHECK(away.Press(guest, plant) == PressStep::Order);
    SECTION("The native call failed")
    {
        Frame();
        CHECK(away.activations.size() == 1);
        CHECK(home.events.empty());
    }
    SECTION("The winner left before the grant")
    {
        Frame(1);
        REQUIRE(host.CountObjects().pendingGrants == 1);
        host.Leave(ben);
        CHECK(host.CountObjects().pendingGrants == 0);
    }
    CHECK_FALSE(home.At(plant).state.harvested);
    CHECK(home.Press(host, plant) == PressStep::Order);
    Frame();
    CHECK(home.picks == 1);
}

TEST_CASE_METHOD(ObjectGames, "A guest's cut waits for the host's web model and stops at a repair",
                 "[objects][world][destruction][req:features/world:E10]")
{
    home.At(web).model = false;
    away.At(web).state.health = 2.2f;
    guest.Objects().Inputs()->Damage(web, 2.2f);
    Frame();
    CHECK(home.damages == 0);
    SECTION("Apply the native cut once the model exists")
    {
        home.At(web).model = true;
        host.Objects().Appeared(web);
        Frame();
        CHECK(home.damages == 1);
        CHECK(home.At(web).state.health == 2.2f);
    }
    SECTION("A repair cancels the pending cut")
    {
        host.Objects().Inputs()->Changed(web, ObjectHealth);
        home.At(web).model = true;
        host.Objects().Appeared(web);
        Frame();
        CHECK(home.damages == 0);
        CHECK(away.At(web).state.health == 10.f);
    }
}

TEST_CASE_METHOD(ObjectGames, "Guest damage, a missing model and a native repair resolve to the latest health",
                 "[objects][world][destruction][req:features/world:E10][req:general/same-on-every-game:R2]")
{
    Join();
    late.At(web).model = false;
    away.At(web).state.health = 2.2f;
    guest.Objects().Inputs()->Damage(web, 2.2f);
    Frame();
    CHECK(home.At(web).state.health == 2.2f);
    CHECK(away.damages == 0);
    CHECK(late.damages == 0);
    home.At(web).state.health = 0.f;
    home.At(web).state.flags.destroyed = true;
    host.Objects().Inputs()->Changed(web, ObjectFlags | ObjectHealth);
    Frame();
    CHECK(away.At(web).state.health == 0.f);
    CHECK(away.At(web).state.flags.destroyed);
    CHECK(away.broken.contains(web));
    CHECK_FALSE(late.broken.contains(web));
    SECTION("The cut waits for 3D")
    {
        late.At(web).model = true;
        third.Objects().Appeared(web);
        Frame();
        CHECK(late.At(web).state.health == 0.f);
        CHECK(late.damages == 1);
        CHECK(late.broken.contains(web));
    }
    SECTION("The replacement model and the repair meet on the same frame")
    {
        home.At(web).state.health = 10.f;
        home.At(web).state.flags.destroyed = false;
        host.Objects().Inputs()->Changed(web, ObjectFlags | ObjectHealth);
        Frame(1); // The repair has reached the inbound queue.
        late.At(web).model = true;
        third.Objects().Appeared(web);
        Frame();
        CHECK(late.damages == 0);
        CHECK_FALSE(late.At(web).state.flags.destroyed);
    }
    SECTION("A repair beats the new model")
    {
        home.At(web).state.health = 10.f;
        home.At(web).state.flags.destroyed = false;
        host.Objects().Inputs()->Changed(web, ObjectFlags | ObjectHealth);
        Frame();
        late.At(web).model = true;
        third.Objects().Appeared(web);
        Frame();
        CHECK(late.At(web).state.health == 10.f);
        CHECK(late.damages == 0);
        CHECK_FALSE(away.At(web).state.flags.destroyed);
        CHECK(away.At(web).state.health == 10.f);
        CHECK_FALSE(away.broken.contains(web));
        CHECK_FALSE(late.broken.contains(web));
    }
}

TEST_CASE("Static edits already in the transferred save do not become fresh party changes",
          "[objects][world][arrival][req:general/arriving-later:R3]")
{
    ObjectGames party(false);
    for (auto* port : {&party.home, &party.away, &party.late})
    {
        port->attached = {door, plant};
        port->At(door).recorded = ObjectOwner | ObjectMove | ObjectScale;
        port->At(door).state.scale = 135;
        port->At(plant).recorded = ObjectHarvest;
        port->At(plant).state.harvested = true;
    }
    party.Frame();
    party.host.Objects().Appeared(door);
    party.Frame();
    party.Join();
    CHECK(party.host.CountObjects().records == 0);
    CHECK(party.home.inspections == 0);
    CHECK(party.away.inspections == 0);
    CHECK(party.late.inspections == 0);

    // The first actual edit after the file is still published.
    party.home.At(door).state.scale = 150;
    party.host.Objects().Inputs()->Changed(door, ObjectScale);
    party.Frame();
    CHECK(party.host.CountObjects().records == 1);
    CHECK(party.away.At(door).state.scale == 150);
    CHECK(party.late.At(door).state.scale == 150);
}

TEST_CASE("A saved open door and a scripted pose are still restored on arrival",
          "[objects][world][arrival][req:features/world:E12][req:general/arriving-later:R1]")
{
    ObjectGames party(false);
    party.home.attached = {door, lever};
    party.home.At(door).recorded = ObjectOpen | ObjectScale;
    party.home.At(door).state.open = true;
    party.home.At(lever).recorded = ObjectGraph;
    party.home.poses[lever] = "Pulled";
    party.Frame();
    party.Join();
    CHECK(party.late.At(door).state.open);
    CHECK(party.late.poses.at(lever) == "Pulled");
    CHECK(party.late.activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "A guest's local change record is corrected even when the host is back at default",
                 "[objects][world][arrival][req:general/same-on-every-game:R4]")
{
    auto& guestDoor = away.At(door);
    guestDoor.state.scale = 225;
    guestDoor.state.owner = 0x77;
    guestDoor.state.pose.position[0] = 140.f;
    guestDoor.recorded = ObjectScale | ObjectOwner | ObjectMove;
    guest.Objects().Appeared(door);
    Frame();
    CHECK(guestDoor.state == home.At(door).state);
    CHECK(home.edits == 0);
}

TEST_CASE_METHOD(ObjectGames, "A door lookup racing attachment still clears the guest's saved edits",
                 "[world][objects][arrival][req:general/arriving-later:R1]")
{
    home.objects.erase(door);
    auto& copy = away.At(door);
    copy.recorded = ObjectOwner | ObjectScale;
    copy.state.owner = 0x77;
    copy.state.scale = 225;
    guest.Objects().Appeared(door);
    Frame(2);
    REQUIRE(home.inspections == 1);
    REQUIRE(copy.state.scale == 225);

    // GetById starts working before the model arrives. No further load event on either game.
    auto& source = home.Put(door, ObjectKind::Door);
    source.model = false;
    source.state.lock = {true, 50};
    Frame();
    CHECK(copy.state == source.state);
    CHECK(away.snaps == 1);
    CHECK(away.activations.empty());
    CHECK(host.CountObjects().records == 0);
    const auto reads = home.inspections;
    Frame(60);
    CHECK(home.inspections == reads);
}

TEST_CASE_METHOD(ObjectGames, "A late interior and its linked door wake only their own waiting guests",
                 "[world][arrival][req:general/arriving-later:R1][req:general/arriving-later:R4]")
{
    constexpr uint32_t shop = 0x165b3;
    home.objects.erase(inside);
    away.Put(shop, ObjectKind::Cell);
    late.Put(shop, ObjectKind::Cell);
    late.attached = {inside};
    Join();
    guest.Objects().Inputs()->Loaded(shop);
    Frame(512);
    const auto reads = home.inspections;
    REQUIRE(reads > 0);
    CHECK(reads < 20);
    CHECK(host.SavePoint()); // A missing read owes no native change.
    Frame(64);
    CHECK(home.inspections == reads);

    // Even the host's load event can run just before registration finishes.
    host.Objects().Inputs()->Loaded(shop);
    Frame(2);
    auto& cell = home.Put(shop, ObjectKind::Cell);
    cell.state.owner = 0x93b17;
    cell.state.access = 0x40;
    auto& passage = home.Put(inside, ObjectKind::Passage);
    passage.state.lock = {false, 50};
    Frame();
    CHECK(away.At(shop).state == cell.state);
    CHECK(late.At(shop).state.owner == 0);
    CHECK(late.At(inside).state.lock == ObjectLock{true, 25});

    // Neither side has a change flag on the near door. The load event still names it.
    host.Objects().Appeared(inside);
    Frame();
    CHECK(late.At(inside).state.lock == passage.state.lock);
    CHECK(away.At(inside).state.lock == ObjectLock{true, 25});
    CHECK(home.edits == 0);
    CHECK(host.CountObjects().records == 0);
}

TEST_CASE_METHOD(ObjectGames, "An interior load answers a waiting guest even when the linked door never gets a model",
                 "[world][arrival][req:general/arriving-later:R1][req:general/arriving-later:R4]")
{
    constexpr uint32_t shop = 0x165b3;
    home.objects.erase(inside);
    auto& copy = late.At(inside);
    copy.state.pose.cell = shop;
    copy.model = false;
    late.attached = {inside};
    Join();
    Frame(100);
    const auto reads = home.inspections;
    REQUIRE(reads > 0);

    // The host registers the passage after the timed retries. Neither game gets a door appearance.
    home.Put(shop, ObjectKind::Cell);
    auto& passage = home.Put(inside, ObjectKind::Passage);
    passage.state.pose.cell = shop;
    passage.state.lock = {false, 50};
    passage.model = false;
    Frame(10);
    REQUIRE(home.inspections == reads);
    REQUIRE(copy.state.lock == ObjectLock{true, 25});
    host.Objects().Inputs()->Loaded(shop);
    Frame();
    CHECK(copy.state.lock == passage.state.lock);
    CHECK(late.edits == 1);
    CHECK(away.At(inside).state.lock == ObjectLock{true, 25});
    CHECK(home.inspections == reads + 1);
    CHECK(home.edits == 0);
    CHECK(host.CountObjects().records == 0);
}

TEST_CASE_METHOD(ObjectGames, "A cell load checks sleeping references once within the frame budget",
                 "[world][arrival][req:general/arriving-later:R1]")
{
    constexpr uint32_t shop = 0x165b3, house = 0x165a8, firstRef = 0x21101, lastRef = firstRef + 8;
    const auto kind = GENERATE(ObjectKind::Other, ObjectKind::Activator);
    away.Put(house, ObjectKind::Cell);
    guest.Objects().Inputs()->Loaded(house);
    away.Put(shop, ObjectKind::Cell);
    guest.Objects().Inputs()->Loaded(shop);
    for (uint32_t form = firstRef; form <= lastRef; ++form)
    {
        auto& copy = away.Put(form, kind);
        copy.state.pose.cell = shop;
        copy.recorded = ObjectOwner;
        copy.state.owner = 0x77;
        guest.Objects().Appeared(form);
    }
    Frame(150);
    const auto reads = home.inspections;
    REQUIRE(reads > 0);

    home.Put(shop, ObjectKind::Cell).state.access = 0x40;
    auto& source = home.Put(lastRef, kind);
    source.state.pose.cell = shop;
    source.model = false;
    source.state.flags.disabled = true;
    host.Objects().Inputs()->Loaded(shop);
    host.Objects().Inputs()->Loaded(shop);
    Frame(1);
    CHECK(home.inspections == reads + 1); // The shop itself goes first.
    Frame(1);
    CHECK(away.At(shop).state.access == 0x40);
    CHECK(home.inspections == reads + 9);
    Frame(100);
    CHECK(home.inspections == reads + 10); // No new retry series or lookup of the unrelated house.
    CHECK(away.At(lastRef).state.flags.disabled);
    CHECK(away.At(lastRef).state.owner == 0);
    CHECK(away.edits == 2);
    CHECK(home.activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "A burst of missing doors cannot evict another guest's shop or all retry at once",
                 "[world][arrival][req:general/arriving-later:R1][req:general/arriving-later:R4]")
{
    Join();
    constexpr uint32_t shop = 0x165b3, firstDoor = 0x21100, count = 260;
    late.Put(shop, ObjectKind::Cell);
    third.Objects().Inputs()->Loaded(shop);
    Frame(2);
    for (uint32_t form = firstDoor; form < firstDoor + count; ++form)
    {
        away.Put(form, ObjectKind::Passage);
        guest.Objects().Appeared(form);
    }
    Frame(2);
    home.Put(shop, ObjectKind::Cell).state.access = 0x40;
    host.Objects().Inputs()->Loaded(shop);
    for (uint32_t form = firstDoor; form < firstDoor + count; ++form)
    {
        home.Put(form, ObjectKind::Passage).state.lock = {true, 25};
        host.Objects().Appeared(form);
    }
    const auto before = home.inspections;
    Frame(1);
    CHECK(home.inspections - before <= 8);
    Frame(40);
    CHECK(late.At(shop).state.access == 0x40);
    CHECK(away.At(firstDoor + count - 1).state.lock.locked);
    CHECK(away.edits == 256);
    const auto reads = home.inspections;
    Frame(80);
    CHECK(home.inspections == reads);
    guest.Objects().Appeared(firstDoor);
    Frame();
    CHECK(away.At(firstDoor).state.lock.locked);
}

TEST_CASE_METHOD(ObjectGames, "A scripted ring's current pose is read again after a guest rebuilds its model",
                 "[objects][world][pose][req:general/arriving-later:R1]")
{
    home.At(lever).recorded = ObjectGraph;
    home.poses[lever] = "Done";
    host.Objects().Appeared(lever);
    Frame();
    Join();
    CHECK(late.poses.at(lever) == "Done");
    late.poses.clear();
    home.poses[lever] = "Moved";
    third.Objects().Appeared(lever);
    Frame();
    CHECK(late.poses.at(lever) == "Moved");
    CHECK(late.clips.empty());
}

TEST_CASE_METHOD(ObjectGames, "One pose per frame, the final scale and owner and no replay on arrival",
                 "[objects][world][join][req:general/arriving-later:R3][req:features/world:E13]")
{
    auto& state = home.At(lever).state;
    for (int i = 0; i < 10; ++i)
    {
        state.pose.position[2] += 1;
        host.Objects().Inputs()->Changed(lever, ObjectMove);
    }
    state.pose.rotation[1] = 1.8f;
    state.owner = 0x1002;
    state.scale = 175;
    host.Objects().Inputs()->Changed(lever, ObjectMove | ObjectScale | ObjectOwner);
    host.Objects().Inputs()->Animate(lever, "Turn");
    Frame();
    CHECK(away.At(lever).state == state);
    CHECK(away.edits == 1);
    CHECK(away.clips == std::vector<std::string>{"Turn"});
    home.poses[lever] = "RingAtStepThree";
    Join();
    CHECK(late.At(lever).state == state);
    CHECK(late.poses.at(lever) == "RingAtStepThree");
    CHECK(late.clips.empty());
    CHECK(late.activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "Trap clips stay ordered and hold later changes for that trap only",
                 "[objects][world][traps][req:general/once:R1]")
{
    host.Objects().Inputs()->Animate(lever, "180For");
    Frame();
    REQUIRE(away.clips == std::vector<std::string>{"180For"});
    away.busy = true;
    host.Objects().Inputs()->Animate(lever, "180Back");
    host.Objects().Inputs()->Animate(lever, "Rearm");
    home.At(lever).state.scale = 120;
    home.At(lever).state.flags.destroyed = true;
    host.Objects().Inputs()->Changed(lever, ObjectScale | ObjectFlags);
    home.At(door).state.scale = 150;
    host.Objects().Inputs()->Changed(door, ObjectScale);
    Frame();
    CHECK(away.At(door).state.scale == 150);
    CHECK(away.At(lever).state.scale == 100);
    CHECK_FALSE(away.At(lever).state.flags.destroyed);
    CHECK(away.clips.size() == 1);
    away.busy = false;
    Frame();
    CHECK(away.clips == std::vector<std::string>{"180For", "180Back", "Rearm"});
    CHECK(away.At(lever).state.flags.destroyed);
    CHECK(away.At(lever).state.scale == 120);
    Join();
    CHECK(late.At(lever).state.scale == 120);
    CHECK(late.clips.empty());
}

TEST_CASE_METHOD(ObjectGames, "A refused trap clip expires without losing a newer clip or the edit behind it",
                 "[objects][world][traps][req:general/once:R1]")
{
    away.busy = true;
    host.Objects().Inputs()->Animate(lever, "180Back");
    Frame();
    REQUIRE(away.clipAttempts > 0);
    now += 10000;
    host.Objects().Inputs()->Animate(lever, "Rearm");
    home.At(lever).state.scale = 120;
    host.Objects().Inputs()->Changed(lever, ObjectScale);
    Frame();
    CHECK(away.At(lever).state.scale == 100);
    CHECK(away.clips.empty());

    now += 6000;
    away.busy = false;
    Frame();
    CHECK(away.clips == std::vector<std::string>{"Rearm"});
    CHECK(away.At(lever).state.scale == 120);
}

// The warehouse's blade FDA71 hung still for a guest who came back to it, while the host's swung.
TEST_CASE_METHOD(ObjectGames, "A trap keeps swinging on a guest whose camera is turned away",
                 "[objects][world][traps][req:general/same-on-every-game:R1]")
{
    const bool seenFirst = GENERATE(true, false);
    away.offCamera = !seenFirst;
    std::vector<std::string> swings;
    for (int swing = 0; swing < 4; ++swing)
    {
        host.Objects().Inputs()->Animate(lever, "Single");
        swings.emplace_back("Single");
        Frame();
        CHECK(away.clips == swings);
        away.offCamera = true;
        now += 8000;
        Frame();
    }
}

TEST_CASE_METHOD(ObjectGames, "Only the guest touching the swinging wall receives its scripted blow",
                 "[world][traps][req:general/own-game-first:R3]")
{
    Join();
    const TrapTouch touch{{lever}, second, TrapTouch::Hit, {1.f, 2.f, 5.f}, {3.f, 4.f, 6.f}, 8, 4, true};
    away.health[second.actor] = 180;
    REQUIRE(ContactStep(false, true, false) == TrapStep::Send);
    REQUIRE(ContactStep(true, false, false) == TrapStep::Drop);
    REQUIRE(ContactStep(false, false, false) == TrapStep::Drop);
    guest.Objects().Inputs()->Touch(touch);
    third.Objects().Inputs()->Touch(touch);
    Frame();
    CHECK(home.contacts == std::vector<TrapTouch>{touch});
    CHECK(away.health.at(second.actor) == 180);
    if (GENERATE(true, false)) // The host script's CannotHit state emits no blow.
    {
        Frame(30);
        CHECK(away.hits.empty());
        CHECK(away.health.at(second.actor) == 180);
        return;
    }
    REQUIRE(HitStep(true, false) == TrapStep::Send);
    const TrapBlow hit{{lever}, second, 30.f, 2.f, .5f, touch.velocity, touch.position, 8};
    host.Objects().Inputs()->Blow(hit);
    Frame();
    CHECK(away.hits == std::vector<TrapBlow>{hit});
    CHECK(away.health.at(second.actor) == 150);
    CHECK(home.hits.empty());
    CHECK(late.hits.empty());
    host.Leave(ben);
    host.Objects().Inputs()->Blow(hit);
    Frame();
    CHECK(away.hits.size() == 1);
}

TEST_CASE_METHOD(ObjectGames, "A world script's explosion stands on every guest's game, where it hurts that game's player",
                 "[world][traps][req:general/own-game-first:R3][req:features/world:E9]")
{
    // PlaceAtMe(explosion) on the host: 13723 makes it and returns no reference, so only the hook's report names it.
    constexpr uint32_t gas = 0xa036f;
    const ScriptBlast blast{gas, DropSite{0x13487, 0, {90, 55, 20}}};
    host.Objects().Inputs()->Blast(blast);
    Frame();
    CHECK(away.blasts == std::vector{blast});
    CHECK(home.blasts.empty()); // the host's engine placed its own
    Join();                     // a one-off: a later arrival never gets an old blast
    CHECK(late.blasts.empty());
    host.Objects().Inputs()->Blast(blast);
    Frame();
    CHECK(away.blasts == std::vector{blast, blast});
    CHECK(late.blasts == std::vector{blast});
    guest.Objects().Inputs()->Blast(blast); // a guest's own placement stays its own
    host.Objects().Inputs()->Blast(ScriptBlast{gas, DropSite{0x13487, 0x3c, {}}});
    Frame(4);
    CHECK(away.blasts.size() == 2);
    CHECK(late.blasts.size() == 1);
    CHECK(home.blasts.empty());
    CHECK(away.spawned.empty()); // never through the any-base placement
}

TEST_CASE_METHOD(ObjectGames, "A guest that cannot run a frame drops the blasts it could not place in time",
                 "[world][traps][req:features/world:E9]")
{
    const ScriptBlast blast{0xa036f, DropSite{0x13487, 0, {90, 55, 20}}};
    // Loading: the guest receives with its updates but runs no frame between them for two seconds.
    for (int i = 0; i < 20; ++i)
    {
        host.Objects().Inputs()->Blast(blast);
        host.UpdateAt(++now);
        host.BetweenFrames();
        Send(host, ana);
        guest.UpdateAt(now += 100);
    }
    now += 2000; // the load goes on: none of them can be placed in time any more
    Frame();
    CHECK(away.blasts.empty());
    host.Objects().Inputs()->Blast(blast);
    Frame();
    CHECK(away.blasts == std::vector{blast});
}

TEST_CASE_METHOD(RideGames, "The driver supplies contacts for a ridden horse until dismount",
                 "[world][traps][mounts][req:features/mounts:R3][req:features/world:E9]")
{
    home.objects.Put(lever, ObjectKind::Activator);
    const TrapTouch contact{{lever}, bay, TrapTouch::Start};
    Drive(benGame);
    benGame.game.Objects().Inputs()->Touch(contact);
    cyGame.game.Objects().Inputs()->Touch(contact);
    Frame(5);
    REQUIRE(home.objects.contacts == std::vector<TrapTouch>{contact});
    // Driving hands the controller to Ben. The host still owns the NPC and runs 37509 once.
    REQUIRE(HitStep(true, true) == TrapStep::Native);
    const TrapBlow hit{{lever}, bay, 30.f};
    home.objects.health[bay.actor] = 180;
    home.objects.Hit(home.objects.At(lever).address, hit);
    auto hurt = Dressed(bay);
    hurt.state.health.current = home.objects.health.at(bay.actor);
    host.Actors().Report(hurt);
    Frame(12);
    CHECK(benGame.actors.actors.at(bay.actor).state.health.current == 150);
    CHECK(cyGame.actors.actors.at(bay.actor).state.health.current == 150);
    CHECK(benGame.objects.hits.empty());
    CHECK(home.actors.actors.at(second.actor).state.health.current == 180);
    benGame.Dismount();
    Frame(8);
    benGame.game.Objects().Inputs()->Touch(contact);
    Frame(5);
    CHECK(home.objects.contacts.size() == 1);
}

TEST_CASE_METHOD(ObjectGames, "Only a matching inherited reference can stand for a saved creation",
                 "[objects][world][create][arrival][req:general/arriving-later:R1][req:general/same-on-every-game:R3]")
{
    constexpr uint32_t form = 0xff012345;
    auto& saved = home.Put(form, ObjectKind::Activator);
    saved.state.pose.position = {111, 222, 333};
    saved.state.scale = 75;
    auto& original = away.Put(form, ObjectKind::Activator);
    original.state.pose = saved.state.pose;
    auto& unrelated = late.Put(form, ObjectKind::Activator);
    unrelated.state.pose.position = {444, 555, 666};
    host.Objects().Appeared(form);
    Frame();
    CHECK(away.births.empty());
    CHECK(original.state.scale == 75);
    Join();
    REQUIRE(late.births.size() == 1);
    CHECK(unrelated.state.scale == 100);
    CHECK(late.At(late.births.front()).state.scale == 75);
    REQUIRE(away.Press(guest, form) == PressStep::Predict);
    Frame();
    CHECK(home.activations == std::vector<ActorLife>{second});
}

TEST_CASE_METHOD(ObjectGames, "Explosion placements stay local even when the child is an ordinary activator",
                 "[world][objects][create][req:general/once:R1]")
{
    constexpr uint32_t form = 0xff013245;
    auto& made = home.Put(form, ObjectKind::Activator);
    host.Objects().Appeared(form);
    host.Objects().Inputs()->Created(made.address, ObjectOrigin::Explosion);
    const auto base = made.base;
    if (GENERATE(false, true))
        made.base = 0; // The handle still resolves, but the first inspection lacks placement details.
    Frame();
    made.base = base;
    host.Objects().Appeared(form);
    host.Objects().Inputs()->Changed(form, ObjectMove);
    Frame();
    CHECK(away.births.empty());
    CHECK(host.CountObjects().records == 0);

    // The engine rewinds temporary numbers. A different handle is a fresh placement.
    ++made.address.handle;
    host.Objects().Appeared(form);
    Frame();
    REQUIRE(away.births.size() == 1);
    ++made.address.handle;
    host.Objects().Inputs()->Created(made.address, ObjectOrigin::Explosion);
    Frame();
    CHECK(away.At(away.births.front()).state.flags.deleted);
    CHECK(away.births.size() == 1);
    Join();
    CHECK(late.births.empty());
}

TEST_CASE_METHOD(ObjectGames, "A late arrival gets a script hazard only while its original still exists",
                 "[world][objects][traps][req:general/arriving-later:R3]")
{
    constexpr uint32_t form = 0xff013345;
    const auto& made = home.Put(form, ObjectKind::Hazard);
    away.hazards.insert(made.base);
    late.hazards.insert(made.base);
    host.Objects().Inputs()->Created(made.address);
    Frame();
    REQUIRE(away.births.size() == 1);
    const bool expired = GENERATE(false, true);
    if (expired)
        home.objects.erase(form); // no final change notification
    Join();
    CHECK(away.At(away.births.front()).state.flags.deleted == expired);
    if (expired)
        CHECK(late.births.empty());
    else
    {
        REQUIRE(late.births.size() == 1);
        CHECK(late.At(late.births.front()).kind == ObjectKind::Hazard);
    }
}

TEST_CASE_METHOD(ObjectGames, "Repeated impacts retire vanished script hazards and local children without a join",
                 "[world][objects][traps][req:general/once:R1][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t child = 0xff015000, patch = 0xff016000, fire = 0x903;
    away.hazards.insert(fire);
    const auto place = [&](uint32_t form, ObjectKind kind, ObjectOrigin origin) {
        auto& made = home.Put(form, kind);
        if (kind == ObjectKind::Hazard)
            made.base = fire;
        host.Objects().Inputs()->Created(made.address, origin);
    };
    // Keep the first pair alive, even while disabled and without models.
    place(child, ObjectKind::Activator, ObjectOrigin::Explosion);
    place(patch, ObjectKind::Hazard, ObjectOrigin::Placed);
    Frame();
    REQUIRE(away.births.size() == 1);
    for (const auto form : {child, patch})
    {
        home.At(form).model = false;
        home.At(form).state.flags.disabled = true;
    }

    for (uint32_t i = 1; i <= 32; ++i)
    {
        place(child + i, ObjectKind::Activator, ObjectOrigin::Explosion);
        place(patch + i, ObjectKind::Hazard, ObjectOrigin::Placed);
        home.checked.clear();
        Frame();
        CHECK(home.checked.size() <= 4);
        REQUIRE(away.births.size() == i + 1);
        home.objects.erase(child + i);
        if (i % 2)
            home.At(patch + i).state.flags.deleted = true;
        else
            home.objects.erase(patch + i);
    }
    // Only blast-generated PHZDs from now on. No dirty signal, cell change or new arrival.
    for (uint32_t i = 0; i < 8; ++i)
    {
        place(0xff017000 + i, ObjectKind::Hazard, ObjectOrigin::Explosion);
        home.checked.clear();
        Frame();
        CHECK(home.checked.size() <= 2);
    }
    REQUIRE(host.CountObjects().records == 1);
    REQUIRE(away.births.size() == 33);
    CHECK_FALSE(away.At(away.births.front()).state.flags.deleted);
    for (size_t i = 1; i < away.births.size(); ++i)
        CHECK(away.At(away.births[i]).state.flags.deleted);
    REQUIRE(home.checked.size() == 2);
    for (const auto address : home.checked)
        CHECK((address.form == child || address.form == patch));

    home.checked.clear();
    const auto reads = home.inspections;
    Frame(40);
    CHECK(home.checked.empty());
    CHECK(home.inspections == reads);
    home.At(child).model = true;
    home.At(child).state.flags.disabled = false;
    host.Objects().Appeared(child);
    Frame();
    CHECK(away.births.size() == 33);
}

TEST_CASE_METHOD(ObjectGames, "A burst retires the old hazards without treating replacement models as fresh casts",
                 "[world][objects][traps][req:general/once:R3][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t firstPatch = 0xff019000;
    for (uint32_t i = 0; i < 12; ++i)
    {
        const auto& made = home.Put(firstPatch + i, ObjectKind::Hazard);
        away.hazards.insert(made.base);
        host.Objects().Inputs()->Created(made.address);
    }
    Frame();
    REQUIRE(away.births.size() == 12);

    // The numbers now resolve to other PHZDs. A single burst should retire the whole old set in small batches.
    for (uint32_t i = 0; i < 12; ++i)
        ++home.At(firstPatch + i).address.handle;
    for (uint32_t i = 0; i < 6; ++i)
        host.Objects().Inputs()->Created(home.Put(0xff01a000 + i, ObjectKind::Hazard).address, ObjectOrigin::Explosion);
    for (int i = 0; i < 3; ++i)
    {
        home.checked.clear();
        Frame(1);
        CHECK(home.checked.size() <= 4);
    }
    REQUIRE(host.CountObjects().records == 0);
    for (uint32_t i = 0; i < 12; ++i)
        host.Objects().Appeared(firstPatch + i);
    Frame();
    CHECK(host.CountObjects().records == 0);
    CHECK(away.births.size() == 12);
    for (const auto form : away.births)
        CHECK(away.At(form).state.flags.deleted);
}

TEST_CASE_METHOD(ObjectGames, "Only the guest's live local placement blocks adoption of a matching saved object",
                 "[world][objects][create][req:general/same-on-every-game:R3][req:general/arriving-later:R1]")
{
    constexpr uint32_t form = 0xff018001;
    auto& local = away.Put(form, ObjectKind::Activator);
    guest.Objects().Inputs()->Created(local.address, ObjectOrigin::Explosion);
    Frame();
    local.model = false;
    local.state.flags.disabled = true;
    for (uint32_t i = 1; i <= 12; ++i)
    {
        const auto& hit = away.Put(form + i, ObjectKind::Hazard);
        guest.Objects().Inputs()->Created(hit.address, ObjectOrigin::Explosion);
        Frame();
        away.objects.erase(form + i);
    }
    local.model = true;
    local.state.flags.disabled = false;
    const bool replaced = GENERATE(false, true);
    if (replaced)
        ++local.address.handle;
    auto& saved = home.Put(form, ObjectKind::Activator);
    saved.state.scale = 75;
    host.Objects().Appeared(form);
    Frame();
    if (replaced)
    {
        CHECK(away.births.empty());
        CHECK(local.state.scale == 75);
    }
    else
    {
        REQUIRE(away.births.size() == 1);
        CHECK(away.At(away.births.front()).state.scale == 75);
        CHECK(local.state.scale == 100);
    }
    REQUIRE_FALSE(away.checked.empty());
    away.checked.clear();
    Frame(40);
    CHECK(away.checked.empty());
}

TEST_CASE_METHOD(ObjectGames, "A reused created form retires the exact former twin",
                 "[world][objects][create][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t form = 0xff010123;
    auto& made = home.Put(form, ObjectKind::Activator);
    made.state.pose.position = {123, 456, 789};
    host.Objects().Inputs()->Created(made.address);
    Frame();
    REQUIRE(away.births.size() == 1);
    const auto firstTwin = away.births.front();
    CHECK(away.At(firstTwin).state.pose == made.state.pose);
    made.address.handle += 5;
    made.state.pose.position[0] = 88;
    host.Objects().Inputs()->Created(made.address);
    Frame();
    REQUIRE(away.births.size() == 2);
    CHECK(away.At(firstTwin).state.flags.deleted);
    CHECK(away.At(away.births.back()).state.pose == made.state.pose);
    late.Put(form, ObjectKind::Activator).state.pose = made.state.pose; // already in the transferred file
    Join();
    CHECK(late.births.empty());
    made.state.scale = 75;
    host.Objects().Inputs()->Changed(form, ObjectScale);
    Frame();
    CHECK(late.At(form).state.scale == 75);
    CHECK(away.At(firstTwin).state.scale == 100);
}

TEST_CASE("Shared globals catch up on join and guests keep personal writes",
          "[globals][world][req:general/same-on-every-game:R4][req:party/each-players-own:R6]")
{
    constexpr uint32_t story = 0x87e1c, mod = 0xfe02a801, beast = 0x2000011, hour = 0x38, vampire = 0xed06d;
    ObjectGames games(false);
    for (auto* port : {&games.home, &games.away, &games.late})
    {
        port->globals[story] = {story, 3.f};
        port->globals[mod] = {mod, 1.f};
        port->globals[beast] = {.form = beast, .value = 8.f, .personal = true};
        port->globals[vampire] = {
            .form = vampire, .value = 0.f, .personal = GlobalReading::CharacterCounter("PlayerIsVampire", false)};
        port->globals[hour] = {.form = hour, .value = 16.f, .calendar = true};
    }
    games.away.globals[story].value = 0.f;
    games.host.Objects().Inputs()->Wrote({story}); // Changed while the initial save was in flight.
    games.away.globals[beast].value = 4.f;
    games.away.globals[vampire].value = 1.f;
    games.away.globals[hour].value = 15.f;
    games.Frame();
    CHECK(games.away.globals[story].value == 3.f);
    CHECK(games.away.globalEdits == 1);
    games.home.globals[story].value = 7.f;
    games.host.Objects().Inputs()->Wrote({story});
    games.host.Objects().Inputs()->Wrote({vampire});
    games.home.globals[beast].value -= 2.f;
    games.host.Objects().Inputs()->Wrote({beast});
    games.away.globals[mod].value = 20.f;
    games.guest.Objects().Inputs()->Wrote({mod, true});
    games.home.globals[mod].value = 99.f;
    games.host.Objects().Inputs()->Wrote({mod});
    games.Frame();
    games.Join();
    CHECK(games.away.globals[story].value == 7.f);
    CHECK(games.late.globals[story].value == 7.f);
    CHECK(games.away.globals[mod].value == 20.f);
    CHECK(games.late.globals[mod].value == 99.f);
    CHECK(games.away.globals[beast].value == 4.f);
    CHECK(games.away.globals[vampire].value == 1.f);
    CHECK(games.home.globals[vampire].value == 0.f);
    CHECK(games.away.globals[hour].value == 15.f);
    games.away.globals[story].value = 123.f;
    games.guest.Objects().Inputs()->Wrote({story});
    games.Frame();
    CHECK(games.away.globals[story].value == 7.f);
    CHECK(games.home.globals[story].value == 7.f);
    CHECK(games.home.globalEdits == 0);
    CHECK(games.home.scans == 0);
    CHECK(games.away.scans == 1);
}

TEST_CASE_METHOD(ObjectGames, "Each flash plays once but an arrival only sees the continuing shader and art",
                 "[world][visual][req:general/same-on-every-game:R2][req:general/once:R1]")
{
    const auto handle = home.At(lever).address.handle;
    home.anchors[43] = {0xff001124, true, second};
    const VisualCue flash{handle, 0, 0x92dec, 0.f};
    const VisualCue shader{handle, 43, 0x1bee0, -1.f};
    VisualCue art{handle, 0, 0x1bee1, 10.f};
    for (const auto& cue : {flash, flash, shader, art})
        host.Objects().Inputs()->Visual(cue);
    Frame();
    CHECK(home.draws.empty());
    REQUIRE(away.draws.size() == 4);
    CHECK(away.draws[0].flash);
    CHECK(away.draws[1].flash);
    CHECK(away.draws[2].facing.body == second);
    CHECK_FALSE(away.draws[2].snapshot);
    art.age = 3.f;
    home.playing = {flash, shader, art, {handle, 0, 0x9988, -1.f}}; // another system's shader
    Join();
    REQUIRE(late.draws.size() == 2);
    CHECK(late.draws[0].snapshot);
    CHECK(late.draws[0].form == shader.form);
    CHECK(late.draws[1].seconds == Approx(7.f));
    CHECK(away.draws.size() == 4);
    host.Objects().Inputs()->Visual({.target = handle, .form = shader.form, .stop = true});
    Frame();
    REQUIRE(late.draws.size() == 3);
    CHECK(late.draws.back().stop);
    CHECK(away.draws.back().stop);
    CHECK(home.draws.empty());
}

TEST_CASE_METHOD(ObjectGames, "A stop cancels a deferred shader and a flash never waits for a later visit",
                 "[world][visual][req:general/once:R1]")
{
    away.At(lever).model = false;
    const auto handle = home.At(lever).address.handle;
    host.Objects().Inputs()->Visual({handle, 0, 0x111, -1.f});
    host.Objects().Inputs()->Visual({handle, 0, 0x222, 0.f});
    host.Objects().Inputs()->Visual({handle, 0, 0x333, -1.f});
    Frame();
    CHECK(away.draws.empty());
    host.Objects().Inputs()->Visual({.target = handle, .form = 0x111, .stop = true});
    Frame();
    now += 2000;
    away.At(lever).model = true;
    guest.Objects().Appeared(lever);
    Frame();
    REQUIRE(away.draws.size() == 2);
    CHECK(away.draws.front().stop);
    CHECK(away.draws.back().form == 0x333);
}

TEST_CASE_METHOD(ObjectGames, "Scripted effects address a player's own body and a created twin by birth",
                 "[world][visual][req:general/same-on-every-game:R2]")
{
    home.anchors[43] = {0xff001124, true, second};
    guest.Objects().Inputs()->Visual({43, 0, 0x99, -1.f});
    host.Objects().Inputs()->Visual({43, 0, 0x111, -1.f});
    const auto& made = home.Put(0xff010123, ObjectKind::Activator);
    host.Objects().Inputs()->Created(made.address);
    host.Objects().Inputs()->Visual({made.address.handle, 0, 0x222, -1.f});
    Frame();
    REQUIRE(away.births.size() == 1);
    REQUIRE(away.targets.size() == 2);
    CHECK(away.targets.front().player);
    CHECK(away.targets.back().form == away.births.front());
    CHECK(away.targets.back().handle == away.At(away.births.front()).address.handle);
    CHECK(away.draws.back().target.object.birth != ActionId{});
    CHECK(home.draws.empty());
}

TEST_CASE("A late join keeps the save baseline and catches a counter restored while in flight",
          "[world][globals][req:general/same-on-every-game:R2]")
{
    ObjectGames games(false);
    constexpr uint32_t saved = 0x3800, restored = 0x3801;
    for (auto* game : {&games.home, &games.away, &games.late})
    {
        game->globals[saved] = {saved, 6.f};
        game->globals[restored] = {restored, 4.f};
    }
    games.Frame();
    games.away.globals[saved].value = 8.f;
    games.guest.Objects().Inputs()->Wrote({saved});
    games.home.globals[restored].value = 12.f;
    games.host.Objects().Inputs()->Wrote({restored});
    games.Frame();
    CHECK(games.away.globals.at(saved).value == 6.f);
    games.late.globals[restored].value = 12.f; // Value in the transferred save.
    games.home.globals[restored].value = 4.f;
    games.host.Objects().Inputs()->Wrote({restored});
    games.Join();
    CHECK(games.late.globals.at(restored).value == 4.f);
    CHECK(games.late.globalEdits == 1);
    CHECK(games.away.globals.at(restored).value == 4.f);
    CHECK(games.home.scans == 0);
}

TEST_CASE_METHOD(ObjectGames, "Only the host runs a guest's scripted lever and both guests play its result",
                 "[objects][activation][req:general/once:R1][req:party/who-the-player-is:R1]")
{
    Join();
    for (auto* port : {&home, &away, &late})
        port->At(lever).kind = ObjectKind::Activator;
    REQUIRE(away.Press(guest, inside) == PressStep::Local);
    REQUIRE(away.Press(guest, lever) == PressStep::Predict);
    Frame();
    REQUIRE(home.activations == std::vector<ActorLife>{second});
    CHECK(home.At(inside).state.lock.locked);
    CHECK(away.clips.empty());
    CHECK(late.clips.empty());
    host.Objects().Inputs()->Animate(lever, "FullPull");
    home.At(inside).state.lock.locked = false;
    host.Objects().Inputs()->Changed(inside, ObjectLocked);
    Frame();
    CHECK_FALSE(late.At(inside).state.lock.locked);
    for (const auto* port : {&away, &late})
    {
        CHECK(port->activations.empty());
        CHECK(port->clips == std::vector<std::string>{"FullPull"});
    }
    CHECK(home.activations.size() == 1);
}

TEST_CASE_METHOD(ObjectGames, "Blocked lever furniture receives both activations without moving",
                 "[objects][activation][req:features/world:E2]")
{
    Join();
    for (auto* port : {&home, &away, &late})
        port->At(lever).blocked = true;
    REQUIRE(away.Press(guest, lever) == PressStep::Order);
    Frame();
    REQUIRE(home.Press(host, lever) == PressStep::Order);
    Frame();
    CHECK(home.activations == std::vector<ActorLife>{second, first});
    for (const auto* port : {&home, &away, &late})
        CHECK(port->clips.empty());
}

TEST_CASE_METHOD(ObjectGames, "A script moving a reference every frame neither floods the log nor grows its history",
                 "[objects][world][req:features/world:E13]")
{
    struct Log
    {
        std::shared_ptr<spdlog::logger> previous{spdlog::default_logger()};
        std::ostringstream lines;
        Log(const Log&) = delete;
        Log(Log&&) = delete;
        Log& operator=(const Log&) = delete;
        Log& operator=(Log&&) = delete;
        Log()
        {
            const auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(lines);
            const auto logger = std::make_shared<spdlog::logger>("object moves", sink);
            logger->set_level(spdlog::level::info);
            spdlog::set_default_logger(logger);
        }
        ~Log()
        {
            spdlog::set_default_logger(previous);
        }
    };
    const Log log;
    for (int i = 1; i <= 60; ++i)
    {
        home.At(lever).state.pose.position[0] = 100.f + static_cast<float>(i);
        host.Objects().Inputs()->Changed(lever, ObjectMove);
        Frame(1);
    }
    Frame();
    CHECK(away.At(lever).state.pose.position[0] == 160.f);
    CHECK(away.edits == 60);
    CHECK(host.CountObjects().records == 1);
    CHECK_FALSE(log.lines.view().contains("object changes"));
}

TEST_CASE_METHOD(ObjectGames, "Disabling an open chest under the host's menu closes both rebuilt lids",
                 "[objects][world][req:features/world:E12]")
{
    auto& chest = home.Put(door, ObjectKind::Chest);
    away.Put(door, ObjectKind::Chest);
    REQUIRE(home.Press(host, door) == PressStep::Local);
    chest.state.open = true;
    host.Objects().Inputs()->Changed(door, ObjectOpen);
    Frame();
    REQUIRE(away.At(door).state.open);
    chest.model = false;
    chest.state.flags.disabled = true;
    chest.state.open = false;
    host.Objects().Inputs()->Changed(door, ObjectOpen | ObjectFlags);
    Frame();
    REQUIRE(away.At(door).state.flags.disabled);
    chest.state.flags.disabled = false;
    host.Objects().Inputs()->Changed(door, ObjectFlags);
    Frame();
    chest.model = away.At(door).model = true;
    host.Objects().Appeared(door);
    guest.Objects().Appeared(door);
    Frame();
    for (auto* port : {&home, &away})
    {
        CHECK_FALSE(port->At(door).state.open);
        CHECK_FALSE(port->At(door).state.flags.disabled);
        CHECK(port->snaps == 1);
    }
}

TEST_CASE_METHOD(ObjectGames, "A scripted destruction flag leaves the guest's chest enabled",
                 "[objects][world][req:general/same-on-every-game:R2]")
{
    home.Put(door, ObjectKind::Chest).state.flags.destroyed = true;
    away.Put(door, ObjectKind::Chest);
    host.Objects().Inputs()->Changed(door, ObjectFlags);
    Frame();
    CHECK(away.At(door).state.flags == ObjectStatus{.destroyed = true});
    home.At(door).state.flags.disabled = true;
    host.Objects().Inputs()->Changed(door, ObjectFlags);
    Frame();
    CHECK(away.At(door).state.flags == ObjectStatus{.disabled = true, .destroyed = true});
    CHECK(away.damages == 0);
}

TEST_CASE_METHOD(ObjectGames, "Host and guest cuts cross a web's cap and the last hit replaces the model",
                 "[objects][destruction][req:features/world:E10][req:general/same-on-every-game:R2]")
{
    Join();
    for (auto* port : {&home, &away, &late})
        port->caps[web] = 9.9f;
    const auto hostCut = [&](float target) {
        home.Cut(web, target);
        host.Objects().Inputs()->Changed(web, ObjectHealth | ObjectFlags);
        Frame();
    };
    const auto guestCut = [&](float target) {
        away.Cut(web, target);
        guest.Objects().Inputs()->Damage(web, away.At(web).state.health);
        Frame();
    };
    late.At(web).model = false;
    SECTION("Two host blows")
    {
        hostCut(0.f);
        REQUIRE(away.At(web).state.health == 9.9f);
        hostCut(0.f);
    }
    SECTION("The host strikes between guest hits")
    {
        guestCut(6.f);
        REQUIRE(home.At(web).state.health == 9.9f);
        guestCut(6.f);
        REQUIRE(home.At(web).state.health == 6.f);
        hostCut(4.f);
        REQUIRE(away.At(web).state.health == 4.f);
        guestCut(0.f);
    }
    CHECK(late.At(web).state.flags.destroyed);
    CHECK_FALSE(late.broken.contains(web));
    late.At(web).model = true;
    third.Objects().Appeared(web);
    Frame();
    for (auto* port : {&home, &away, &late})
    {
        CHECK(port->At(web).state.health == 0.f);
        CHECK(port->At(web).state.flags.destroyed);
        CHECK(port->broken.contains(web));
    }
}

TEST_CASE("A transferred save skips old static edits and receives only the final in-flight object changes",
          "[objects][arrival][req:general/arriving-later:R1][req:general/arriving-later:R3]")
{
    FakeWorld home, away;
    SaveGames games{{.objects = &home}, {.objects = &away}};
    constexpr uint32_t start = 0x60000;
    for (uint32_t form = start; form < start + 256; ++form)
    {
        auto& here = home.Put(form, ObjectKind::Other);
        here.recorded = ObjectScale;
        here.state.scale = 150;
        games.host.Objects().Inputs()->Changed(form, ObjectScale);
        away.Put(form, ObjectKind::Other) = here; // Native edits already carried in the ESS.
    }
    home.Put(door, ObjectKind::Door).state.open = true;
    home.At(door).recorded = ObjectOpen;
    away.Put(door, ObjectKind::Door);
    home.Put(lever, ObjectKind::Lever);
    away.Put(lever, ObjectKind::Lever);
    home.poses[lever] = "Raised";
    games.host.Objects().Inputs()->Changed(door, ObjectOpen);
    games.host.Objects().Inputs()->Animate(lever, "Raise");
    games.Frame(4);
    REQUIRE(games.host.CountObjects().records == 258);
    // Skyrim drops one change flag without a visible change. That scale now lives only in memory.
    home.At(start + 3).recorded = 0;
    games.host.Objects().Inputs()->Changed(start + 3, ObjectScale);
    away.At(start + 3).recorded = 0;
    away.At(start + 3).state.scale = 100;
    games.Frame(2);
    REQUIRE(games.host.Enter(ben, games.brought));
    games.Frame(4);
    REQUIRE(games.writer.key == games.guest.Entry().key);
    CHECK(games.host.CountObjects().records == 3);
    for (int i = 1; i <= 40; ++i)
    {
        home.At(start).state.scale = static_cast<uint16_t>(150 + i);
        games.host.Objects().Inputs()->Changed(start, ObjectScale);
        games.Frame();
    }
    home.At(start + 1).state.scale = 100;
    home.At(start + 1).recorded = 0;
    games.host.Objects().Inputs()->Changed(start + 1, ObjectScale);
    games.Frame(2);
    games.PickUp();
    games.Frame(24);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    CHECK(away.At(start).state.scale == 190);
    CHECK(away.At(start + 1).state.scale == 100);
    CHECK(away.At(start + 2).state.scale == 150);
    CHECK(away.At(start + 3).state.scale == 150);
    CHECK(away.At(door).state.open);
    CHECK(away.poses.at(lever) == "Raised");
    CHECK(away.clips.empty());
    CHECK(away.inspections == 5);
}

TEST_CASE_METHOD(RideGames, "An effect on a player's camera shows on that player's game alone",
                 "[world][visual][arrival][req:general/same-on-every-game:R2][req:party/each-players-own:R9]")
{
    constexpr uint32_t fluff = 0xb94ec, shader = 0x1bee0;
    home.objects.anchors[20] = {0x14, true};
    home.objects.anchors[43] = {0xff001124, true, second};
    const VisualCue camera{.target = 20, .form = fluff, .lifetime = -1.f, .camera = true};
    const VisualCue glow{.target = 20, .form = shader, .lifetime = -1.f};
    const auto input = host.Objects().Inputs();
    input->Visual(camera);
    input->Visual(glow);
    Frame(8);
    const auto shown = [](const RiderGame& aGame, uint32_t aForm) {
        return std::ranges::count(aGame.objects.draws, aForm, &WorldVisual::form);
    };
    // The host's glow is on its copies. The fluff drifts in front of the host's own eyes.
    CHECK(shown(benGame, shader) == 1);
    CHECK(shown(benGame, fluff) == 0);
    CHECK(shown(cyGame, fluff) == 0);
    input->Visual({.target = 43, .form = fluff, .lifetime = -1.f, .camera = true});
    Frame(8);
    REQUIRE(shown(benGame, fluff) == 1);
    CHECK(benGame.objects.draws.back().camera);
    CHECK(benGame.objects.targets.back().player);
    CHECK(shown(cyGame, fluff) == 0);

    home.objects.playing = {camera, glow};
    guests.push_back(&late);
    REQUIRE(host.Enter(dan, {CharacterId{883}, fourth}));
    Frame(3);
    host.Files({home.files.key, home.files.saved});
    Frame(28);
    REQUIRE(late.game.Entry().phase == EntryPhase::Ready);
    CHECK(shown(late, shader) == 1);
    CHECK(shown(late, fluff) == 0);
}

TEST_CASE_METHOD(RideGames, "A newer guest file cannot prune the edit still owed to an older loading guest",
                 "[world][objects][arrival][req:general/arriving-later:R5]")
{
    constexpr uint32_t pillar = 0x61503;
    RiderGame newer(PlayerId{54}, {SubjectId{58}, LifeId{1}});
    for (auto* game : {&home, &benGame, &cyGame, &late, &newer})
        game->objects.Put(pillar, ObjectKind::Other).state.scale = 100;
    const auto admit = [&](RiderGame& visitor, CharacterId id) {
        guests.push_back(&visitor);
        REQUIRE(host.Enter(visitor.player, {id, visitor.body}));
        Frame(4);
        REQUIRE(home.files.key == visitor.game.Entry().key);
        host.Files({home.files.key, home.files.saved});
        Frame(30);
    };
    late.files.result = LoadResult::Pending;
    admit(late, CharacterId{883});
    REQUIRE(late.files.loads == 1);
    home.objects.At(pillar).recorded = ObjectScale;
    home.objects.At(pillar).state.scale = 165;
    host.Objects().Inputs()->Changed(pillar, ObjectScale);
    Frame(4);
    REQUIRE(benGame.objects.At(pillar).state.scale == 165);

    // Only the second native file has the new scale. It needs no network correction.
    newer.objects.At(pillar) = home.objects.At(pillar);
    admit(newer, CharacterId{884});
    REQUIRE(newer.game.Entry().phase == EntryPhase::Ready);
    CHECK(newer.objects.inspections == 0);
    CHECK(host.CountObjects().records == 1);
    REQUIRE(late.objects.At(pillar).state.scale == 100);
    const auto finished = late.files.FinishLoad();
    REQUIRE(finished.transfer);
    late.game.Loaded(*finished.transfer);
    Frame(30);
    REQUIRE(late.game.Entry().phase == EntryPhase::Ready);
    CHECK(late.objects.At(pillar).state.scale == 165);
    CHECK(late.objects.inspections == 1);
}

TEST_CASE_METHOD(RideGames, "A wall hits the host and a free NPC once while guests only observe their health",
                 "[traps][world][req:general/once:R1][req:features/world:E9]")
{
    const auto wall = home.objects.Put(lever, ObjectKind::Activator).address;
    for (const auto body : {first, grey})
    {
        REQUIRE(ContactStep(true, true, false) == TrapStep::Native);
        REQUIRE(ContactStep(false, false, false) == TrapStep::Drop);
        REQUIRE(HitStep(false, false) == TrapStep::Drop);
        REQUIRE(HitStep(true, true) == TrapStep::Native);
        home.objects.health[body.actor] = 180;
        home.objects.Hit(wall, {{lever}, body, 30.f});
        auto report = Dressed(body);
        report.state.health.current = home.objects.health.at(body.actor);
        host.Actors().Report(report);
    }
    Frame(12);
    CHECK(home.objects.hits.size() == 2);
    for (const auto* guest : {&benGame, &cyGame})
    {
        CHECK(guest->objects.hits.empty());
        CHECK(guest->actors.actors.at(first.actor).state.health.current == 150);
        CHECK(guest->actors.actors.at(grey.actor).state.health.current == 150);
        CHECK(home.actors.actors.at(guest->body.actor).state.health.current == 180);
    }
}

TEST_CASE("Each beast perk refund updates only its shared pool and a guest's spend reaches zero",
          "[world][globals][beast-refund][req:party/each-players-own:E4][req:party/each-players-own:R1]")
{
    ObjectGames games(false);
    const bool wolf = GENERATE(false, true);
    const uint32_t pool = wolf ? 0x2006939 : 0x2006938;
    const uint32_t other = wolf ? 0x2006938 : 0x2006939;
    constexpr uint32_t story = 0x87e1c;
    for (auto* port : {&games.home, &games.away, &games.late})
    {
        port->globals[pool] = {.form = pool, .value = 8, .beastPoints = true};
        port->globals[other] = {.form = other, .value = 12, .beastPoints = true};
        port->globals[story] = {story, 1};
    }
    games.away.globals.at(pool).value = games.away.globals.at(other).value = 0;
    games.host.Objects().Inputs()->Wrote({pool});
    games.host.Objects().Inputs()->Wrote({other});
    games.Frame();
    REQUIRE(games.away.globals.at(pool).value == 8);
    REQUIRE(games.away.globals.at(other).value == 12);
    const auto initial = games.away.globalEdits;
    const auto hostWrite = [&](float value) {
        games.home.globals.at(pool).value = value;
        games.host.Objects().Inputs()->Wrote({pool});
        games.Frame();
        CHECK(games.away.globals.at(pool).value == value);
        CHECK(games.away.globals.at(other).value == 12);
    };
    hostWrite(6);
    CHECK(games.away.globalEdits == initial + 1);
    hostWrite(0);
    CHECK(games.away.globalEdits == initial + 2);
    games.Join();
    REQUIRE(games.late.globals.at(pool).value == 0);
    hostWrite(2);
    // Both menus spent a point against the same reading. Neither gets to replace the other's delta.
    games.away.globals.at(pool).value = games.late.globals.at(pool).value = 1;
    games.guest.Objects().Inputs()->Wrote({pool, false, -1});
    games.third.Objects().Inputs()->Wrote({pool, false, -1});
    games.guest.Objects().Inputs()->Wrote({story, false, 7});
    games.Frame();
    for (auto* game : {&games.home, &games.away, &games.late})
    {
        CHECK(game->globals.at(pool).value == 0);
        CHECK(game->globals.at(other).value == 12);
        CHECK(game->globals.at(story).value == 1);
    }
}

TEST_CASE_METHOD(ObjectGames, "A host pick and a guest pick retain the level but a guest cell job cannot unlock a door",
                 "[world][objects][req:features/world:E3][req:general/same-on-every-game:R2]")
{
    home.At(door).state.lock = {true, 50};
    host.Objects().Inputs()->Changed(door, ObjectLocked);
    Frame();
    REQUIRE(away.At(door).state.lock == ObjectLock{true, 50});
    // A guest world event on the other door precedes the real pick in the same frame.
    away.At(inside).state.lock.locked = false;
    guest.Objects().Inputs()->Changed(inside, ObjectLocked);
    const auto before = away.ReadPress(door);
    away.At(door).state.lock.locked = false;
    guest.Objects().Inputs()->FinishLocal(before, away.ReadPress(door));
    Frame();
    CHECK(home.At(door).state.lock == ObjectLock{false, 50});
    CHECK((home.At(door).recorded & ObjectLocked) != 0);
    CHECK(home.At(inside).state.lock == ObjectLock{true, 25});

    away.At(inside).state.lock.locked = true;
    home.At(inside).state.lock.locked = false;
    host.Objects().Inputs()->Changed(inside, ObjectLocked);
    home.At(door).state.open = true;
    host.Objects().Inputs()->Changed(door, ObjectOpen);
    Frame();
    CHECK(away.At(inside).state.lock == ObjectLock{false, 25});
    Join();
    CHECK(late.At(door).state.lock == ObjectLock{false, 50});
    CHECK(late.At(door).state.open);
}

TEST_CASE_METHOD(ObjectGames, "A linked door reads its far lock on arrival even with no local change on the near door",
                 "[world][arrival][req:features/world:E3][req:general/arriving-later:R1]")
{
    const bool ownerOpened = GENERATE(false, true);
    // 20223 gives the far lock through the near reference. Only that unseen side has a change flag.
    home.At(inside).state.lock = {!ownerOpened, 50};
    late.At(inside).state.lock = {ownerOpened, 50};
    late.attached = {inside};
    Join();
    REQUIRE(late.At(inside).state.lock == home.At(inside).state.lock);
    CHECK(home.edits == 0);
    CHECK(host.CountObjects().records == 0);
    home.At(inside).state.lock.locked = ownerOpened;
    host.Objects().Inputs()->Changed(inside, ObjectLocked);
    Frame();
    CHECK(late.At(inside).state.lock == ObjectLock{ownerOpened, 50});
    CHECK(late.activations.empty());
}

TEST_CASE_METHOD(ObjectGames, "A house purchase changes the cell owner for present and arriving guests",
                 "[world][ownership][req:party/the-partys:R8]")
{
    constexpr uint32_t house = 0x165a8;
    for (auto* port : {&home, &away, &late})
        port->Put(house, ObjectKind::Cell);
    home.At(house).state.owner = 0xdb1;
    host.Objects().Inputs()->Changed(house, RecordedFields(true, 8));
    Frame();
    CHECK(away.At(house).state.owner == 0xdb1);
    Join();
    CHECK(late.At(house).state.owner == 0xdb1);
}

TEST_CASE_METHOD(ObjectGames, "An owned shop opens live and a new visit corrects either stale access flag",
                 "[world][crime][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t shop = 0x165b3;
    for (auto* port : {&home, &away})
        port->Put(shop, ObjectKind::Cell).state.owner = 0x93b17;
    const bool opened = GENERATE(false, true);
    home.At(shop).state.access = opened ? 0x40 : 0;
    away.At(shop).state.access = opened ? 0 : 0x40;
    guest.Objects().Inputs()->Loaded(shop);
    Frame();
    REQUIRE(away.At(shop).state.access == home.At(shop).state.access);
    CHECK(away.At(shop).state.owner == 0x93b17);
    CHECK(host.CountObjects().records == 0);
    home.At(shop).state.access = opened ? 0 : 0x40;
    host.Objects().Inputs()->Changed(shop, RecordedFields(true, 2));
    Frame();
    CHECK(away.At(shop).state.access == home.At(shop).state.access);
    CHECK(away.At(shop).state.owner == 0x93b17);
}

TEST_CASE_METHOD(ObjectGames, "The host's console gives a new loose stack one shared identity",
                 "[dev-commands][console][req:features/tools:R6][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t cheese = 0x64b33;
    const DropSite site{0x13487, 0, {90, 55, 20}};
    home.sites[first.actor] = site;
    home.items.insert(cheese);
    const auto place = ConsoleEdit("PlaceAtMe", "player.placeatme 64B33 2", 0x14);
    REQUIRE(place);
    REQUIRE(host.Objects().Inputs()->Console(*place, false));
    Frame(12);
    REQUIRE(a.twins.size() == 1);
    const auto id = a.twins.begin()->first;
    for (const auto* inventory : {&a, &b})
    {
        REQUIRE(inventory->twins.size() == 1);
        const auto& stack = inventory->loose.at(inventory->twins.at(id));
        CHECK(stack.stack == Quantity{StackKey{ItemId{cheese}}, 2});
        CHECK(stack.site == site);
    }
}

TEST_CASE_METHOD(ObjectGames, "The host's log names each console line it did not run",
                 "[dev-commands][console][req:features/tools:R6]")
{
    // Cheese that nobody can stand to place, a box that does not exist, and a line from an earlier life.
    const WorldCommand nowhere{first, WorldOp::Place, 0x64b33}, missing{first, WorldOp::Disable, 0x1a0ff};
    const WorldCommand stale{{second.actor, LifeId{9}}, WorldOp::Place, 0x64b33};
    for (const auto& line : {nowhere, missing})
        REQUIRE(host.Objects().Inputs()->Console(line, false));
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestWorldCommand>(stale));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frame(2);
    CHECK(std::ranges::is_permutation(home.refused, std::vector{nowhere, missing, stale}));
    CHECK(home.spawned.empty());

    // A line whose player is gone before the host gets to it.
    const WorldCommand last{second, WorldOp::Place, 0x64b33};
    sender.Send(MessageFrom<RequestWorldCommand>(last));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    host.UpdateAt(++now);
    host.Leave(ben);
    Frame(2);
    CHECK(std::ranges::find(home.refused, last) != home.refused.end());
    CHECK(a.twins.empty());
}

TEST_CASE_METHOD(ObjectGames, "A trap placed by the host's console stands once on both games",
                 "[dev-commands][console][req:features/tools:R6][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t trap = 0x7144d, made = 0xff013346;
    home.sites[first.actor] = DropSite{0x13487, 0, {90, 55, 20}};
    home.solid.insert(trap);
    home.onSpawn = [&](uint32_t base, const DropSite&) {
        auto& row = home.Put(made, ObjectKind::Other);
        row.base = base;
        host.Objects().Inputs()->Created(row.address); // 13723's hook, as for any native placement
    };
    const auto place = ConsoleEdit("PlaceAtMe", "player.placeatme 7144D 1", 0x14);
    REQUIRE(place);
    REQUIRE(host.Objects().Inputs()->Console(*place, false));
    Frame(12);
    REQUIRE(home.spawned == std::vector{trap});
    CHECK(a.twins.empty());
    REQUIRE(away.births.size() == 1);
    CHECK(away.At(away.births.front()).base == trap);
}

TEST_CASE_METHOD(ObjectGames, "A guest relays bounded console placements and leaves other lines to Skyrim",
                 "[dev-commands][console][req:features/tools:R6]")
{
    const auto input = guest.Objects().Inputs();
    const auto list = ConsoleEdit("PlaceAtMe", "player.placeatme FE001237 8", 0x14);
    REQUIRE(list);
    REQUIRE(input->Console(*list, true));
    CHECK_FALSE(ConsoleEdit("PlaceAtMe", "player.placeatme FE001237 9", 0x14));
    CHECK_FALSE(ConsoleEdit("PlaceAtMe", "player.placeatme FF000800 1", 0x14));
    const auto posted = input->Drain();
    REQUIRE(posted.size() == 1);
    REQUIRE(std::holds_alternative<WorldCommand>(posted.front()));
    CHECK(std::get<WorldCommand>(posted.front()) == WorldCommand{{}, WorldOp::Place, 0xfe001237, 8});
}

TEST_CASE_METHOD(RideGames, "A guest's console places a single item and NPC at its copy and toggles a shared chest",
                 "[world][console][req:features/tools:R6][req:general/same-on-every-game:R2]")
{
    constexpr uint32_t cheese = 0x64b33, npc = 0xa2c8e, made = 0xff010112, box = 0x1a001;
    for (auto* player : {&home, &benGame, &cyGame})
        player->objects.Put(box, ObjectKind::Chest);
    const DropSite site{0x13487, 0, {90, 55, 20}};
    home.objects.sites[second.actor] = site;
    home.objects.items.insert(cheese);
    home.objects.npcs.insert(npc);
    home.objects.onSpawn = [&](uint32_t base, const DropSite& at) {
        REQUIRE(at == site);
        auto actor = Dressed({});
        actor.looks.base = base;
        home.actors.population = std::vector<NpcObservation>{{made, 23, actor}};
        home.playback.locations[23] = {hall, 90, 55, 20};
    };
    const auto console = benGame.game.Objects().Inputs();
    const auto place = ConsoleEdit("PlaceAtMe", "player.placeatme 64B33 1", 0x14);
    REQUIRE(place);
    REQUIRE(console->Console(*place, false));
    Frame(12);
    REQUIRE(home.bag.twins.size() == 1);
    const auto id = home.bag.twins.begin()->first;
    for (const auto* player : {&home, &benGame, &cyGame})
    {
        REQUIRE(player->bag.twins.size() == 1);
        const auto& stack = player->bag.loose.at(player->bag.twins.at(id));
        CHECK(stack.stack == Quantity{StackKey{ItemId{cheese}}, 1});
        CHECK(stack.site == site);
    }
    const auto spawn = ConsoleEdit("PlaceAtMe", "player.placeatme A2C8E 1", 0x14);
    REQUIRE(spawn);
    REQUIRE(console->Console(*spawn, false));
    Frame(3);
    REQUIRE(home.objects.spawned == std::vector{npc});
    // The native census can precede the console edit on its frame. Cross the next 100 ms read.
    now += 100;
    Frame(16);
    for (const auto* visitor : guests)
    {
        CHECK(visitor->objects.spawned.empty());
        CHECK(visitor->actors.created.at(NpcSubject(made)) == CopyKind::Created);
        CHECK(visitor->actors.actors.at(NpcSubject(made)).looks.base == npc);
    }

    for (const bool disable : {true, false})
    {
        const auto edit = ConsoleEdit(disable ? "Disable" : "Enable", disable ? "disable" : "enable", box);
        REQUIRE(edit);
        REQUIRE(console->Console(*edit, false));
        Frame(8);
        for (auto* player : {&home, &benGame, &cyGame})
            CHECK(player->objects.At(box).state.flags.disabled == disable);
    }
}

TEST_CASE_METHOD(RideGames, "A guest's personal MoveTo on a stable horse moves the host life and both guest copies",
                 "[world][scripts][req:general/same-on-every-game:R2][req:party/each-players-own:R9]")
{
    constexpr uint32_t marker = 0x1c001;
    home.actors.population = std::vector<NpcObservation>{{711, 44, Dressed(bay)}, {712, 45, Dressed(grey)}};
    home.playback.locations[44] = {hall, 5, 0, 0};
    home.objects.Put(marker, ObjectKind::Other).state.pose.position = {900, 200, 10};
    home.objects.onMove = [&](uint32_t handle, const ObjectPose& pose) {
        REQUIRE(handle == 44);
        home.playback.locations[handle] = {hall, pose.position[0], pose.position[1], pose.position[2]};
    };
    now += 200;
    Frame(16);
    const auto horse = benGame.actors.actors.at(bay.actor).key;
    GameInput input;
    input.objects.store(benGame.game.Objects().Inputs());
    const auto view = benGame.game.ScriptInput()->View();
    ScriptInvocation call{view, {world, {{}, {}, ben, second}}};
    CHECK_FALSE(call.MoveCopy(horse, marker, {}, true));
    call.cause.personal = true;
    CHECK_FALSE(call.MoveCopy(horse, 0xff000111, {}, true));
    const auto destination = GENERATE(0, 1, 2, 3);
    std::optional<ActorKey> copy;
    uint32_t form = marker;
    home.objects.actorPlaces[first.actor].position = {25, 0, 0};
    if (destination == 1)
    {
        form = 0x14; // npc.MoveTo(Game.GetPlayer()) on Ben, not Ana.
        home.objects.actorPlaces[second.actor].position = {900, 200, 10};
    }
    if (destination >= 2)
    {
        const auto target = destination == 2 ? grey : third;
        copy = benGame.actors.actors.at(target.actor).key;
        form = copy->form;
        home.objects.actorPlaces[target.actor].position = {900, 200, 10};
    }
    const auto offset = destination ? std::array{2.f, 3.f, 4.f} : std::array<float, 3>{};
    const auto proposed = call.MoveCopy(horse, form, offset, true, copy);
    REQUIRE(proposed);
    const auto move = *proposed;
    CHECK(move.marker == (destination ? 0 : marker));
    if (destination)
        CHECK(move.target == (copy ? copy->body : second));
    input.MoveNpc(move); // Not yet ready.
    input.playing = true;
    input.replaced = true;
    input.MoveNpc(move);
    input.replaced = false;
    auto stale = move;
    stale.actor.life = LifeId{77};
    input.MoveNpc(stale);
    stale.actor = first;
    input.MoveNpc(stale);
    stale = move;
    stale.marker = 0;
    stale.target = {second.actor, LifeId{78}};
    input.MoveNpc(stale);
    Frame(12);
    CHECK(home.objects.moves.empty());
    CHECK(host.CountObjects().ignoredMoves == 3);
    CHECK(home.playback.locations.at(44).x == 5);

    input.MoveNpc(move);
    Frame(10);
    now += 200;
    Frame(16);
    REQUIRE(home.objects.moves == std::vector{horse.body});
    const auto& actual = home.playback.locations.at(44);
    CHECK(actual.x == 900 + offset[0]);
    CHECK(actual.y == 200 + offset[1]);
    CHECK(actual.z == 10 + offset[2]);
    for (const auto* visitor : guests)
    {
        CHECK(visitor->objects.moves.empty());
        const auto& seen = visitor->playback.positions.at(bay.actor);
        CHECK(seen.x == actual.x);
        CHECK(seen.y == actual.y);
        CHECK(seen.z == actual.z);
    }
}
