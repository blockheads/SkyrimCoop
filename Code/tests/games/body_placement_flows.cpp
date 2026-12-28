#include <inventory/rules/Drops.h>
#include <Messages/BodyMessages.h>
#include <core/ReferenceTypes.h>
#include <fake/BodyGames.h>
#include <set>
#include <map>
#include <cmath>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "A console move crosses a plate in consecutive commands and never simulates inside it",
                 "[physics][placed][req:features/physics:R1][req:features/physics:E5]")
{
    home.native.Add(saucer, 300);
    away.native.Add(saucer, 300);
    auto& source = home.native.Add(bucket, 300);
    source.placed = source.changed = true;
    source.axis = 'X';
    Frame();
    source.sample.parts.front().position.y = 60;
    source.placed = source.changed = true;
    source.axis = 'Y';
    Frame();
    source.sample.parts.front().position.z = 80;
    source.placed = source.changed = true;
    source.axis = 'Z';
    for (int i = 0; i < 16; ++i)
    {
        Frame();
        const auto& p = away.native.At().sample.parts.front().position;
        if (p.x == 300)
        {
            CHECK(p.y == 60);
            CHECK(p.z == 80);
        }
    }
    CHECK(away.native.At().sample.parts == source.sample.parts);
    CHECK_FALSE(away.native.At().awake);
    CHECK(away.native.Count(BodyWrite::Place) == 1);
    CHECK(away.native.At(saucer).sample.parts.front().position.x == 300);
}

TEST_CASE_METHOD(BodyGames, "A host placement beats a touch at the old location and a guest rest still in transit",
                 "[physics][placed][req:features/physics:R1]")
{
    auto& source = away.native.At();
    float to = 800;
    SECTION("A stale touch reaches the host before the replacement is shown")
    {
        to = GENERATE(25.f, 800.f); // Even a place closer than a fast push travels.
        home.native.Move(bucket, to);
        home.native.At().placed = true;
        Frame();
        REQUIRE(source.sample.parts.front().position.x == 0);
        source.touched = true;
        away.native.Move(bucket, 12);
    }
    SECTION("A console move interrupts the fall or its reliable rest")
    {
        source.touched = true;
        away.native.Move(bucket, 18);
        Frame(8);
        REQUIRE(home.Track().writer == ben);
        dropMotion = true;
        away.native.Move(bucket, 135);
        const int delay = GENERATE(-1, 0, 1, 3, 8, 15);
        if (delay >= 0)
        {
            for (int i = 0; i < 50 && !away.Track().resting; ++i)
                Frame();
            REQUIRE(away.Track().resting);
            Frame(delay);
        }
        home.native.Move(bucket, 800);
        home.native.At().placed = true;
    }
    Frame(60);
    CHECK(home.native.At().sample.parts.front().position.x == to);
    CHECK(source.sample.parts.front().position.x == to);
    CHECK_FALSE(source.awake);
    CHECK(away.Track().resting);
}

TEST_CASE_METHOD(BodyGames, "A host frame delayed past a guest hit and rest cannot pull the bucket back",
                 "[physics][mover][req:features/physics:R1]")
{
    home.native.At().touched = true;
    home.native.Move(bucket, 90);
    Frame(7);
    auto old = away.Track().latest;
    REQUIRE(away.Track().writer == ana);
    auto& hand = away.native.At();
    hand.touched = true;
    away.native.Move(bucket, 130);
    Frame(7);
    REQUIRE(home.Track().writer == ben);
    CHECK(home.native.Count(BodyWrite::Steer) > 0);
    away.native.writes.clear();
    away.native.Move(bucket, 150);
    Frame(46);
    REQUIRE(away.Track().resting);
    old.tick = now + 200;
    Session stream(world, ana, ana);
    REQUIRE(stream.Admit(ana));
    REQUIRE(stream.Admit(ben));
    HostOutput(stream).RelayPose(MessageFrom<NotifyBodySample>(Coop::BodyPoint{old}), ana);
    auto packets = stream.Outgoing();
    REQUIRE(packets.size() == 1);
    away.game.Bind(ana).Receive(std::move(packets.front().bytes));
    Frame(7);
    CHECK(hand.sample.parts.front().position.x == 150);
    CHECK(home.native.At().sample.parts.front().position.x == Approx(150).margin(0.5));
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(away.native.Count(BodyWrite::Steer) == 0);
}

TEST_CASE_METHOD(BodyGames, "A host confirms the guest's rest one contact step before sleeping and wakes for real drift",
                 "[physics][confirmed-rest][req:features/physics:E5][req:features/physics:R1]")
{
    away.native.At().touched = true;
    Frame(7);
    dropMotion = true;
    away.native.Move(bucket, 185);
    for (int i = 0; i < 50 && home.native.Count(BodyWrite::Place) == 0; ++i)
        Frame();
    REQUIRE(home.native.Count(BodyWrite::Place) == 1);
    CHECK(home.native.At().awake);
    const auto accepted = away.Track().latest.action;
    Frame(5);
    CHECK_FALSE(home.native.At().awake);
    CHECK(away.Track().latest.action == accepted);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    home.native.Move(bucket, 210);
    Frame(9);
    CHECK_FALSE(away.Track().resting);
    CHECK(away.Track().writer == ana);
    home.native.Move(bucket, 316);
    Frame(40);
    CHECK(lost > 0);
    CHECK(away.Track().resting);
    CHECK(away.native.At().sample.parts.front().position.x == 316);
}

TEST_CASE_METHOD(BodyGames, "A guest blast displaces two untouched objects, then repeated wakes need only steering",
                 "[physics][kept-rest][req:features/physics:E4][req:features/physics:R1]")
{
    away.native.Move(bucket, 91);
    Frame(2);
    away.native.Move(saucer, 140);
    Frame(6);
    for (const auto id : {bucket, saucer})
    {
        CHECK(away.native.At(id).sample.parts.front().position.x == 0);
        CHECK_FALSE(away.native.At(id).awake);
    }
    CHECK(away.native.Count(BodyWrite::Place) == 2);
    away.native.writes.clear();
    const auto& part = away.native.At().sample.parts.front();
    for (int i = 0; i < 48; ++i)
    {
        const auto from = part.position.x;
        away.native.Move(bucket, from + 1.4f);
        Frame();
        CHECK(std::abs(part.position.x - from) < 2);
        CHECK(std::abs(part.position.x) < 5);
    }
    Frame(14);
    CHECK(away.native.Count(BodyWrite::Steer) >= 40);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(part.position.x == Approx(0).margin(0.5));
}

TEST_CASE_METHOD(BodyGames, "A rack placement stays up through a neighbor's active island and sleeps when it can",
                 "[physics][placed][req:features/physics:E1][req:features/physics:R1]")
{
    away.native.neighborMoving = true;
    auto& item = home.native.Add(bucket, 120);
    item.sample.parts.front().position.z = 400;
    item.changed = true;
    Frame(6);
    for (int i = 0; i < 36; ++i)
    {
        home.native.Move(saucer, 3.f * static_cast<float>(i));
        Frame();
        CHECK(away.native.At().sample.parts.front().position.z == 400);
        CHECK(away.native.At().awake);
    }
    away.native.neighborMoving = false;
    Frame(4);
    CHECK(away.native.At().sample.parts.front().position.z == 400);
    CHECK_FALSE(away.native.At().awake);
}

TEST_CASE_METHOD(BodyGames, "A script's keyframe prevents a claim until the reference is dynamic again",
                 "[physics][traps][req:features/physics:E3][req:features/physics:E9]")
{
    home.native.Keyframe(bucket);
    Frame(5);
    REQUIRE(away.native.keyframed.contains(bucket));
    away.native.At().touched = true;
    Frame(5);
    CHECK_FALSE(host.Physics().Current(bucket));
    // A push already on the wire also fails the host's dynamic model read.
    auto sample = away.native.At().sample;
    sample.tick = now;
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestBodyEdit>({BodyChange::Touch, second, sample}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frame(5);
    CHECK_FALSE(host.Physics().Current(bucket));
    CHECK(home.native.Count(BodyWrite::Steer) == 0);
    home.native.Free(bucket, 2);
    Frame(5);
    REQUIRE_FALSE(away.native.keyframed.contains(bucket));
    away.native.At().touched = true;
    away.native.Move(bucket, 42);
    Frame(6);
    CHECK(home.Track().writer == ben);
}

TEST_CASE_METHOD(BodyGames, "A script moving a prop each frame supplies every pose, including repeated writes to one axis",
                 "[physics][placed][req:features/physics:R1]")
{
    const char axis = GENERATE(char{}, 'X', 'Y', 'Z');
    auto& prop = home.native.At(saucer);
    auto& copy = away.native.At(saucer);
    std::vector<float> seen;
    for (int i = 1; i <= 18; ++i)
    {
        if (i <= 12)
        {
            auto& p = prop.sample.parts.front().position;
            (axis == 'Z' ? p.z : axis == 'Y' ? p.y : p.x) = 96.f * static_cast<float>(i);
            prop.placed = prop.changed = true;
            prop.axis = axis;
        }
        Frame();
        const auto& p = copy.sample.parts.front().position;
        const float at = axis == 'Z' ? p.z : axis == 'Y' ? p.y : p.x;
        if (at != 0.f && (seen.empty() || at != seen.back()))
            seen.push_back(at);
    }
    REQUIRE(seen.size() == 12);
    for (size_t i = 0; i < seen.size(); ++i)
        CHECK(seen[i] == 96.f * static_cast<float>(i + 1));
    CHECK_FALSE(copy.awake);
    CHECK(home.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "A late swing cannot take a prop that became keyframed during flight",
                 "[physics][traps][req:features/physics:E3][req:features/physics:E9]")
{
    home.native.At(saucer).touched = true;
    home.native.Move(saucer, 80);
    Frame(6);
    REQUIRE(away.Track(saucer).writer == ana);
    away.native.At(saucer).touched = true;
    away.native.Move(saucer, 145);
    Frame(); // The new claim is on the wire.
    home.native.keyframed.insert(saucer);
    home.native.scene.settings.push_back({{saucer.subject, 4, false}, home.native.At(saucer).model});
    Frame(7);
    CHECK(away.native.keyframed.contains(saucer));
    CHECK_FALSE(host.Physics().Current(saucer));
    CHECK_FALSE(away.game.Physics().Current(saucer));
    Frame(70); // Even the original writer's timeout cannot resurrect the flight.
    CHECK_FALSE(host.Physics().Current(saucer));
    CHECK(home.native.At(saucer).sample.parts.front().position.x == 80);
}

TEST_CASE_METHOD(BodyGames, "A body the host's game moves streams as a flight, and a script's move is still a placement",
                 "[physics][placed][req:features/physics:R1]")
{
    // Skyrim marks a moving body's reference moved each frame (19826 follows its node); the fake does the same.
    REQUIRE(home.native.followNode);
    const auto fall = [&](float aFrom) {
        for (int i = 1; i <= 8; ++i)
        {
            home.native.Move(bucket, aFrom + 10.f * static_cast<float>(i));
            Frame();
        }
    };
    SECTION("The host's own motion is a flight the guest steers, then one rest")
    {
        fall(0);
        CHECK_FALSE(home.Track().resting);
        CHECK(away.native.Count(BodyWrite::Steer) > 0);
        CHECK(away.native.Count(BodyWrite::Place) == 0);
        home.native.At().awake = false;
        Frame(60);
        CHECK(away.native.Count(BodyWrite::Place) <= 1);
        CHECK(away.native.At().sample.parts.front().position.x == Approx(80).margin(2));
    }
    SECTION("A script's SetPosition during that motion still places it, and the guest shows the place")
    {
        fall(0);
        REQUIRE_FALSE(home.Track().resting);
        home.native.Move(bucket, 800);
        home.native.At().placed = true; // outside 19826: followed stays false
        Frame(5);
        CHECK(home.Track().resting);
        CHECK(home.Track().latest.parts.front().position.x == 800);
        Frame(30);
        CHECK(away.native.At().sample.parts.front().position.x == 800);
    }
}

TEST_CASE_METHOD(BodyGames, "A loose item the save made, knocked by the guest's own physics, returns to the host's rest",
                 "[physics][image][kept-rest][req:features/physics:R1]")
{
    // The Dwemer spoon FF000F87: no party drop row, named from the loaded image on both games.
    constexpr BodyId spoon{ImageId(0xff000f87)};
    home.native.Add(spoon);
    away.native.Add(spoon);
    Frame(3);
    away.native.Move(spoon, 7);
    Frame(8);
    CHECK(away.native.At(spoon).sample.parts.front().position.x == Approx(0).margin(0.5));
    CHECK_FALSE(away.native.At(spoon).awake);
    CHECK(home.native.At(spoon).sample.parts.front().position.x == 0);
}

TEST_CASE_METHOD(BodyGames, "An item dropped while both play lies in one place wherever it is moved or kicked",
                 "[physics][drops][req:features/physics:R1]")
{
    const BodyId mug{DropId(ActionId{77})};
    REQUIRE(host.HostItems());
    host.HostItems()->Place({mug.subject, plainMug, true, {}, {mug.subject}, 1});
    home.native.Add(mug);
    away.native.Add(mug);
    Frame(5);
    const auto& here = home.native.At(mug);
    const auto& there = away.native.At(mug);
    SECTION("The host sets it down elsewhere, one axis at a time, and it falls")
    {
        auto& body = home.native.At(mug);
        constexpr BodyVector spot{200, 60, 100};
        for (const char axis : {'Z', 'X', 'Y'})
        {
            auto& p = body.sample.parts.front().position;
            (axis == 'Z' ? p.z : axis == 'Y' ? p.y : p.x) = axis == 'Z' ? spot.z : axis == 'Y' ? spot.y : spot.x;
            body.sample.root.x = p.x;
            body.placed = body.changed = true;
            body.axis = axis;
            Frame(2);
        }
        for (const float z : {80.f, 60.f, 40.f, 20.f})
        {
            body.sample.parts.front().position.z = z;
            body.changed = body.awake = true;
            Frame();
        }
        body.awake = false;
    }
    SECTION("The guest kicks it")
    {
        away.native.At(mug).touched = true;
        for (int i = 1; i <= 8; ++i)
        {
            away.native.Move(mug, 20.f * static_cast<float>(i));
            Frame();
        }
        away.native.At(mug).awake = false;
        CHECK(home.Track(mug).writer == ben);
    }
    SECTION("The host kicks it")
    {
        home.native.At(mug).touched = true;
        for (int i = 1; i <= 8; ++i)
        {
            home.native.Move(mug, 20.f * static_cast<float>(i));
            Frame();
        }
        home.native.At(mug).awake = false;
    }
    Frame(60);
    const auto& a = here.sample.parts.front().position;
    const auto& b = there.sample.parts.front().position;
    CHECK(a.x > 100);
    CHECK(std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) < 0.5f);
}

TEST_CASE_METHOD(BodyGames, "One loose body a contact holds off its rest ends there asleep instead of being steered",
                 "[physics][rest][req:features/physics:R1]")
{
    // MQ206's bloody skull: after its collide step a contact held it 1 degree turned, and the guest steered it for good.
    const auto turned = [](const BodyRead& aRead) { return std::abs(aRead.sample.parts.front().rotation.x) > 1e-4f; };
    away.native.contactTurn[saucer] = 0.0175f;
    home.native.Add(saucer, 120).changed = true;
    Frame(4);
    REQUIRE(away.native.Count(BodyWrite::Place) == 1);
    CHECK(turned(away.native.At(saucer)));
    // Steered within the window, then put on the rest asleep once.
    Frame(80);
    CHECK(away.native.Count(BodyWrite::PlaceAsleep) == 1);
    CHECK_FALSE(away.native.At(saucer).awake);
    CHECK_FALSE(turned(away.native.At(saucer)));
    CHECK(away.native.At(saucer).sample.parts.front().position.x == 120);
    away.native.writes.clear();
    Frame(60);
    CHECK(away.native.writes.empty());

    SECTION("A newer rest starts the window again")
    {
        // A script puts it elsewhere on the host: a new rest.
        auto& moved = home.native.At(saucer);
        moved.sample.root.x = moved.sample.parts.front().position.x = 250;
        moved.changed = moved.placed = true;
        Frame(90);
        REQUIRE(away.Track(saucer).latest.parts.front().position.x == 250);
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) == 1);
        CHECK(away.native.At(saucer).sample.parts.front().position.x == 250);
        CHECK_FALSE(away.native.At(saucer).awake);
        CHECK(home.native.At(saucer).sample.parts.front().position.x == 250);
    }
    SECTION("The guest's own push after that still asks the host")
    {
        away.native.At(saucer).touched = true;
        away.native.Move(saucer, 135);
        Frame(12);
        CHECK(away.Track(saucer).writer == ben);
        CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(135).margin(0.01));
        CHECK(away.native.At(saucer).sample.parts.front().position.x == Approx(135).margin(0.01));
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) == 0);
    }
}

TEST_CASE_METHOD(BodyGames, "A body a contact holds off its rest lets the island around it sleep",
                 "[physics][rest][req:features/physics:R1]")
{
    // The Bannered Mare: eight host rests a contact held off on the guest were steered every frame, and the 23
    // neighbours sharing their islands stayed awake with them, on the guest only.
    std::vector<BodyId> held, neighbours;
    std::map<BodyId, uint32_t> island;
    for (uint32_t i = 0; i < 31; ++i)
    {
        const BodyId id{SubjectId{0xC9000 + i}};
        (i < 8 ? held : neighbours).push_back(id);
        away.native.Add(id, static_cast<float>(i) * 10);
        island[id] = i % 8;
        home.native.Add(id, static_cast<float>(i) * 10 + (i < 8 ? 3.f : 0.f)).changed = true;
    }
    for (const auto id : held)
        away.native.contactTurn[id] = 0.0175f;
    // A member of an island steered this frame keeps every member awake. Otherwise each sleeps, except a body placed
    // this frame (its collide step).
    away.native.after = [&](std::span<const BodyCommand> aCommands) {
        std::set<uint32_t> steered;
        std::set<BodyId> placed;
        for (const auto& command : aCommands)
        {
            if (command.write == BodyWrite::Steer && island.contains(command.id))
                steered.insert(island.at(command.id));
            if (command.write == BodyWrite::Place)
                placed.insert(command.id);
        }
        for (const auto& [id, group] : island)
            if (steered.contains(group))
                away.native.At(id).awake = true;
            else if (!placed.contains(id))
                away.native.At(id).awake = false;
    };
    Frame(30);
    CHECK(std::ranges::any_of(neighbours, [&](BodyId aId) { return away.native.At(aId).awake; }));
    Frame(70);
    away.native.writes.clear();
    Frame(30);
    CHECK(away.native.Count(BodyWrite::Steer) == 0);
    for (const auto id : held)
    {
        CHECK_FALSE(away.native.At(id).awake);
        CHECK(away.native.At(id).sample.parts.front().rotation.x == 0);
    }
    for (const auto id : neighbours)
        CHECK_FALSE(away.native.At(id).awake);
}

// A weapon rack's script (WeaponRackMidACTIVATOR) keyframes the sword and moves it onto the rack, 110 units up.
TEST_CASE_METHOD(BodyGames, "An item a script keyframes and moves shows where the host's script put it",
                 "[physics][placed][traps][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    auto& prop = home.native.At(saucer);
    // MoveToNode runs MoveTo_Impl (56626): it disables and enables the reference, a new 3D still keyframed.
    const auto move = [&] {
        prop.sample.root.z = 110;
        prop.sample.parts.front().position.z = 110;
        prop.placed = prop.changed = true;
        ++prop.model;
    };
    SECTION("Keyframed, then moved")
    {
        home.native.Keyframe(saucer);
        Frame(3);
        move();
    }
    // A trap's soul gem (MagicTrap): the reference is without a 3D for some frames after the move.
    SECTION("Keyframed and moved at once, its new 3D some frames later")
    {
        home.native.Keyframe(saucer);
        home.native.unloaded.insert(saucer);
        Frame(3);
        move();
        home.native.unloaded.erase(saucer);
    }
    SECTION("Keyframed, then moved, its new 3D some frames later")
    {
        home.native.Keyframe(saucer);
        Frame(3);
        home.native.unloaded.insert(saucer);
        Frame(70);
        JoinObserver();
        CHECK_FALSE(observer.native.keyframed.contains(saucer));
        move();
        home.native.unloaded.erase(saucer);
    }
    SECTION("Moved, then keyframed")
    {
        move();
        Frame();
        home.native.Keyframe(saucer);
    }
    SECTION("A player arriving after the move")
    {
        home.native.Keyframe(saucer);
        Frame(3);
        move();
        Frame(40);
        JoinObserver();
        Frame(40);
        CHECK(observer.native.At(saucer).sample.parts.front().position.z == 110);
    }
    // The host checks a keyframed item's place once a second and sends it only when it changed.
    Frame(40);
    CHECK(away.native.keyframed.contains(saucer));
    CHECK(away.native.At(saucer).sample.parts.front().position.z == 110);
    CHECK(away.native.keyframedPlaces == 1);
    Frame(80);
    CHECK(away.native.keyframedPlaces == 1);
    // The guest's own move of its keyframed copy stays there: no request, and the host's item stays put.
    CHECK(home.native.At(saucer).sample.parts.front().position.z == 110);
    CHECK(home.native.Count(BodyWrite::Steer) == 0);
    CHECK(home.native.Count(BodyWrite::Place) == 0);
    CHECK_FALSE(host.Physics().Current(saucer));
}

// The move's new 3D sometimes comes back dynamic (a warehouse soul gem, 1 arrival in 7), after its move mark is spent.
TEST_CASE_METHOD(BodyGames, "An item a script moved rests where the host has it, also when its new 3D is free",
                 "[physics][placed][traps][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    auto& prop = home.native.At(saucer);
    prop.sample.root.z = prop.sample.parts.front().position.z = -13; // Each game's fell before the script held it.
    away.native.At(saucer).sample.root.z = away.native.At(saucer).sample.parts.front().position.z = -12;
    home.native.Keyframe(saucer);
    const bool seenHeld = GENERATE(true, false), seenGone = GENERATE(true, false);
    // The guest's own 3D can be away when both messages come: its gem is back still held, and the rest waits for it.
    const bool guestLate = GENERATE(true, false);
    if (seenHeld)
        Frame(40);
    home.native.unloaded.insert(saucer);
    Frame(seenGone ? 70 : 1);
    if (guestLate)
        away.native.unloaded.insert(saucer);
    ++prop.model;
    prop.sample.root.z = prop.sample.parts.front().position.z = 0;
    home.native.keyframed.erase(saucer);
    home.native.unloaded.erase(saucer);
    if (guestLate)
    {
        Frame(45);
        away.native.keyframed.insert(saucer);
        away.native.unloaded.erase(saucer);
        Frame();
    }
    Frame(80);
    CHECK_FALSE(away.native.keyframed.contains(saucer));
    CHECK(away.native.At(saucer).sample.parts.front().position.z == 0);
    CHECK(prop.sample.parts.front().position.z == 0);
    CHECK_FALSE(home.native.keyframed.contains(saucer));
    JoinObserver();
    Frame(40);
    CHECK(observer.native.At(saucer).sample.parts.front().position.z == 0);
    // It is a free item again: a guest's player can push it.
    away.native.Move(saucer, 40);
    away.native.At(saucer).touched = true;
    Frame(40);
    CHECK(prop.sample.parts.front().position.x == 40);
}

TEST_CASE_METHOD(BodyGames, "An item still falling when its new 3D is free lands on the floor, on every game",
                 "[physics][placed][traps][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    home.native.Keyframe(saucer);
    Frame(40);
    auto& prop = home.native.At(saucer);
    auto& part = prop.sample.parts.front();
    ++prop.model;
    prop.sample.root.z = part.position.z = 128;
    part.linear.z = -60;
    home.native.keyframed.erase(saucer);
    for (int i = 0; i < 200; ++i)
    {
        if (part.linear.z != 0)
            part.position.z = std::max(0.f, part.position.z + part.linear.z * home.native.seconds);
        if (part.position.z == 0)
            part.linear.z = 0;
        prop.sample.root.z = part.position.z;
        Frame();
    }
    CHECK(part.position.z == 0); // The host never put its own to sleep in the air.
    CHECK_FALSE(away.native.keyframed.contains(saucer));
    CHECK(std::abs(away.native.At(saucer).sample.parts.front().position.z) < 1.f);
}

// Whiterun's goblet D27B0 falls into a cell that is not loaded while the players stand in the market.
TEST_CASE_METHOD(BodyGames, "An item that fell into a cell not loaded stands where it fell from, on every game",
                 "[physics][placed][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    const bool atHome = GENERATE(true, false), atAway = GENERATE(true, false);
    if (atHome)
        home.native.Strand(saucer, 64);
    if (atAway)
        away.native.Strand(saucer, 32);
    const auto stands = [](BodyGame& aGame) {
        const auto& sample = aGame.native.At(saucer).sample;
        CHECK(sample.parts.front().position.x == 0);
        CHECK(sample.root.x == 0);
        CHECK(sample.root.pitch == 0);
    };
    Frame(40);
    stands(home);
    stands(away);
    JoinObserver();
    Frame(40);
    // Held by the host's, or by its own engine: it does not fall again.
    CHECK(home.native.keyframed.contains(saucer) == atHome);
    CHECK(away.native.keyframed.contains(saucer) == (atHome || atAway));
    CHECK(observer.native.keyframed.contains(saucer) == atHome);
    const bool guestFirst = GENERATE(true, false);
    (guestFirst ? away : home).native.groundLoaded = true;
    Frame(40);
    CHECK(away.native.keyframed.contains(saucer) == (guestFirst ? atHome : atAway && !atHome));
    home.native.groundLoaded = away.native.groundLoaded = true;
    Frame(40);
    for (auto* game : {&home, &away, &observer})
    {
        CHECK_FALSE(game->native.keyframed.contains(saucer));
        stands(*game);
    }
}

// An interior's item that moves while no interior is current: Skyrim looks for its ground outdoors (19826).
TEST_CASE_METHOD(BodyGames, "An item stranded in an interior is free again where it stood, on every game",
                 "[physics][placed][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    const bool atHome = GENERATE(true, false), atAway = GENERATE(true, false);
    for (auto* game : {&home, &away})
        game->native.groundLoaded = true; // its own cell
    if (atHome)
        home.native.Strand(saucer, 1);
    if (atAway)
        away.native.Strand(saucer, 2);
    Frame(40);
    for (auto* game : {&home, &away})
    {
        CHECK_FALSE(game->native.keyframed.contains(saucer));
        CHECK(game->native.At(saucer).sample.parts.front().position.x == 0);
    }
}

TEST_CASE_METHOD(BodyGames, "A script's keyframe holds every part where the host holds it, wherever a part fell first",
                 "[physics][placed][traps][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    // A beehive (F50EE): its bottom part fell on the guest before the host's keyframe reached it.
    const PartPlace top{{0, 0, 261}, {}}, hung{{0, 0, 216}, {}}, fallen{{11, 350, -134}, {0, 0.7071068f, 0, 0.7071068f}};
    home.native.partNodes[saucer] = {top, hung};
    away.native.partNodes[saucer] = {top, fallen};
    // Fallen on the guest only, or on both with the host's part back on the hive after the first send.
    if (const bool bothFell = GENERATE(false, true); !bothFell)
        home.native.Keyframe(saucer);
    else
    {
        home.native.partNodes[saucer] = {top, fallen};
        home.native.Keyframe(saucer);
        Frame(40);
        REQUIRE(away.native.partNodes[saucer].back() == fallen);
        home.native.partNodes[saucer] = {top, hung};
    }
    Frame(40);
    CHECK(away.native.keyframed.contains(saucer));
    CHECK(away.native.partNodes[saucer] == std::vector{top, hung});
    // The host's item and parts stay as they are: the guest sends nothing.
    CHECK(home.native.partNodes[saucer] == std::vector{top, hung});
    CHECK(home.native.Count(BodyWrite::Steer) == 0);
    CHECK(home.native.Count(BodyWrite::Place) == 0);
    SECTION("Another model's parts are left alone")
    {
        away.native.partNodes[saucer] = {fallen};
        home.native.partNodes[saucer] = {top, {{0, 0, 200}, {}}};
        Frame(40);
        CHECK(away.native.partNodes[saucer] == std::vector{fallen});
    }
}

TEST_CASE_METHOD(BodyGames, "A keyframed item's place ends when the script frees it or a player takes it",
                 "[physics][placed][traps][req:features/physics:R1][req:features/physics:E9]")
{
    auto& prop = home.native.At(saucer);
    home.native.Keyframe(saucer);
    Frame(3);
    prop.sample.root.z = prop.sample.parts.front().position.z = 110;
    prop.placed = prop.changed = true;
    ++prop.model; // MoveTo_Impl's disable and enable (56626)
    Frame(40);
    REQUIRE(away.native.At(saucer).sample.parts.front().position.z == 110);
    SECTION("The script makes it dynamic again")
    {
        home.native.Free(saucer, 1);
        Frame(40);
        CHECK_FALSE(away.native.keyframed.contains(saucer));
    }
    SECTION("A player takes it off the rack")
    {
        // The reference leaves the world on both games; the taker drops it later, elsewhere.
        host.HostItems()->Place({saucer.subject, plainMug, false});
        home.native.unloaded.insert(saucer);
        away.native.unloaded.insert(saucer);
        Frame(40);
        host.HostItems()->Place({saucer.subject, plainMug, true});
        home.native.unloaded.erase(saucer);
        away.native.unloaded.erase(saucer);
        home.native.keyframed.erase(saucer);
        ++prop.model;
        ++away.native.At(saucer).model;
        away.native.Move(saucer, 300);
        away.native.At(saucer).sample.root.z = away.native.At(saucer).sample.parts.front().position.z = 5;
        Frame(40);
        CHECK(away.native.At(saucer).sample.parts.front().position.z == 5);
    }
    // Nothing pulls it back to the rack.
    away.native.At(saucer).sample.root.z = away.native.At(saucer).sample.parts.front().position.z = 7;
    Frame(80);
    CHECK(away.native.keyframedPlaces == 1);
    CHECK(away.native.At(saucer).sample.parts.front().position.z == 7);
}

TEST_CASE_METHOD(BodyGames, "An item that settled by itself where no game could read it lies as the host has it",
                 "[physics][placed][req:general/same-on-every-game:R1]")
{
    const auto count = [&] { return home.native.reads[saucer] + away.native.reads[saucer]; };
    home.native.At(saucer).sample.root.x = home.native.At(saucer).sample.parts.front().position.x = -2;
    SECTION("While the guest's cell loaded")
    {
        away.native.SettleInLoad(saucer, 3);
    }
    SECTION("As its new model took its 3D away")
    {
        away.native.Move(saucer, 3);
        away.native.At(saucer).awake = false;
        away.native.unloaded.insert(saucer);
        Frame(40);
        REQUIRE(away.native.At(saucer).sample.root.x == 3);
        ++away.native.At(saucer).model;
        away.native.unloaded.erase(saucer);
    }
    SECTION("Before the host's cell was there to answer")
    {
        home.native.unloaded.insert(saucer);
        away.native.SettleInLoad(saucer, 3);
        Frame(80);
        REQUIRE(away.native.At(saucer).sample.root.x == 3);
        home.native.unloaded.erase(saucer);
    }
    Frame(80);
    CHECK(away.native.At(saucer).sample.parts.front().position.x == Approx(-2).margin(0.5));
    CHECK(home.native.At(saucer).sample.root.x == -2);
    CHECK_FALSE(away.native.At(saucer).awake);
    // One question an item: nothing watches it once it lies there.
    Frame(120);
    const auto seen = count();
    Frame(120);
    CHECK(count() - seen <= 10);
}

TEST_CASE_METHOD(BodyGames, "An item that never moved is asked about by nobody",
                 "[physics][placed][req:features/physics:R1]")
{
    away.native.At(saucer).sample.root.x = away.native.At(saucer).sample.parts.front().position.x = 0.5f;
    Frame(120);
    CHECK(away.native.reads[saucer] == 0);
    CHECK_FALSE(home.Has(saucer));
    CHECK_FALSE(away.Has(saucer));
}
