#include <Messages/StoryCallMessages.h>
#include <algorithm>
#include <copy/rules/Population.h>
#include <fake/ArrivalPackets.h>
#include <fake/TravelGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(TravelGames, "Only the guest leader's accepted map trip advances the shared clock",
                 "[time][world][travel][req:features/travel:R1][req:general/once:R1]")
{
    const auto followsHost = [&] {
        // The fake host stands still between advances. Guests project at most the
        // elapsed 15 frames from the last authoritative update, on the same date.
        REQUIRE(home.clock.local.calendar);
        for (const auto* peer : {&away, &other})
        {
            REQUIRE(peer->clock.local.calendar);
            CHECK(peer->clock.advances == 0);
            auto seen = *peer->clock.local.calendar;
            const auto& expected = *home.clock.local.calendar;
            CHECK(seen.Time >= expected.Time);
            CHECK(seen.Time <= expected.Time + 15 * 16 * expected.TimeScale / 3600000.f);
            seen.Time = expected.Time;
            CHECK(seen == expected);
        }
    };
    REQUIRE(home.clock.local.calendar == TimeModel{20, 22.5f, 201, 11, 31, 83});
    away.native.markers.emplace(88, road);
    away.native.skippedHours = 2.75f;
    other.native.skippedHours = 4; // Even if a following engine reports elapsed time.
    away.native.queue = QueuedMove{{}, 88};
    Frames(15);
    Together(road);
    CHECK(home.clock.advances == 1);
    CHECK(home.clock.local.calendar == TimeModel{20, 1.25f, 202, 0, 1, 84});
    followsHost();

    // The host's native calendar already advanced during its own travel.
    home.clock.Advance(1.5f);
    home.native.skippedHours = 1.5f;
    home.native.markers.emplace(72, inn);
    home.native.queue = QueuedMove{{}, 72};
    Frames(15);
    Together(inn);
    CHECK(home.clock.advances == 2);
    CHECK(home.clock.local.calendar == TimeModel{20, 2.75f, 202, 0, 1, 84});
    followsHost();

    // Each native advance counts at most one midnight. Keep both days and the remainder.
    const auto before = home.clock.advances;
    away.native.skippedHours = 48.5f;
    away.native.queue = QueuedMove{{}, 88};
    Frames(15);
    Together(road);
    CHECK(home.clock.advances == before + 3);
    CHECK(home.clock.local.calendar == TimeModel{20, 3.25f, 202, 0, 3, 86});
    followsHost();
}

TEST_CASE_METHOD(TravelGames, "A guest's door takes everyone before it loads, then its actual landing wins",
                 "[travel][req:features/travel:R1][req:features/travel:R3]")
{
    DressPlayers();
    home.native.menu = true;
    other.native.dialogue = true;
    away.native.loading = true;
    away.native.queue = QueuedMove{jail, 0, true};
    unsigned sentTrip{};
    for (int i = 0; i < 10; ++i)
    {
        Frames();
        sentTrip += DeliverGuestRequests(guest, host, kPartyTravelRequest, true);
    }
    REQUIRE(sentTrip > 0);
    CHECK(away.native.Here() == inn);
    CHECK(home.native.Here() == jail);
    CHECK(other.native.Here() == jail);
    CHECK_FALSE(home.native.menu);
    CHECK_FALSE(other.native.dialogue);
    CHECK(away.native.follows.empty());
    auto settled = jail;
    settled.place.y += 3;
    settled.place.yaw = 2.6f;
    away.native.landing = settled;
    now += 45000;
    Frames(2);
    away.native.loading = false;
    Frames(15);
    Together(settled);
    CopiesAt(settled);
    REQUIRE(host.Movement().Current(second.actor));
    CHECK(host.Movement().Current(second.actor)->latest.place == settled.place);
    CHECK(away.native.nativeMoves == 1);
    CHECK(home.native.nativeMoves == 1);
    CHECK(other.native.nativeMoves == 1);
    Frames(20);
    CHECK(home.native.nativeMoves == 1);
}

TEST_CASE_METHOD(TravelGames, "Either player's door takes both followers while the leader is still loading",
                 "[travel][req:general/own-game-first:R5][req:features/travel:R1]")
{
    const bool hostLeads = GENERATE(false, true);
    auto& leader = hostLeads ? home.native : away.native;
    const auto& follower = hostLeads ? away.native : home.native;
    leader.loading = true;
    leader.queue = QueuedMove{cave, 0, true};
    Frames(10);
    CHECK(leader.Here() == inn);
    CHECK(leader.follows.empty());
    CHECK(follower.Here() == cave);
    CHECK(other.native.Here() == cave);
    leader.loading = false;
    Frames(15);
    Together(cave);
    for (const auto* game : {&home, &away, &other})
        CHECK(game->native.nativeMoves == 1);
}

TEST_CASE_METHOD(TravelGames, "A host still loading can follow a guest whose marker changed cells",
                 "[travel][req:features/travel:R1][req:features/travel:R3]")
{
    home.native.loading = true;
    away.native.landing = cave;
    away.native.queue = QueuedMove{jail, 0, true};
    Frames(12);
    REQUIRE(away.native.Here() == cave);
    REQUIRE(home.native.Here() == inn);
    now += 45000;
    Frames(3);
    home.native.loading = false;
    Frames(16);
    Together(cave);
    CHECK(home.native.nativeMoves == 2);
}

TEST_CASE_METHOD(TravelGames, "A follower that stepped off the spot stays there after the leader's late arrival",
                 "[travel][req:features/travel:R3]")
{
    DressPlayers();
    home.native.queue = QueuedMove{cave, 0, true};
    home.native.loading = true;
    Frames(10);
    REQUIRE(away.native.Here() == cave);
    auto walked = cave;
    walked.place.x += 400;
    away.native.Stand(walked);
    Frames(3);
    home.native.loading = false;
    for (int i = 0; i < 30; ++i)
    {
        Frames();
        CHECK(away.native.Here() == walked);
    }
    CHECK(home.playback.positions.at(second.actor) == walked.place);
    CHECK(other.playback.positions.at(second.actor) == walked.place);
    CHECK(away.native.nativeMoves == 1);
    CHECK(other.native.Here() == cave);
}

TEST_CASE_METHOD(TravelGames, "Local scripted displacement stays personal and a jail release still leads",
                 "[travel][crime][req:features/travel:R1]")
{
    DressPlayers();
    const bool hostMoves = GENERATE(false, true);
    auto& mover = hostMoves ? home : away;
    auto& bystander = hostMoves ? away : home;
    const auto body = hostMoves ? first : second;
    auto local = inn;
    local.place.x += 500;
    mover.native.queue = QueuedMove{local};
    Frames(30);
    CHECK(bystander.native.Here() == inn);
    CHECK(other.native.Here() == inn);
    CHECK(mover.native.Here() == local);
    CHECK(mover.native.nativeMoves == 1);
    CHECK(bystander.native.nativeMoves == 0);
    CHECK(other.native.nativeMoves == 0);
    CHECK(bystander.playback.positions.at(body.actor) == local.place);
    CHECK(other.playback.positions.at(body.actor) == local.place);

    Outdoors();
    auto release = road;
    release.place.x = 4100;
    release.place.cell = SubjectId{0x105};
    home.native.Stand(release);
    host.Trips().Gate()->Moved({TravelGate::Step::Run});
    Frames(10);
    Together(release);
    CopiesAt(release);
    CHECK(home.native.follows.empty());
}

TEST_CASE_METHOD(TravelGames, "The later of two simultaneous trips wins even with an earlier move in flight",
                 "[travel][req:features/travel:R1]")
{
    home.native.loading = true;
    away.native.queue = QueuedMove{cave};
    other.native.queue = QueuedMove{jail};
    Frames(8);
    home.native.loading = false;
    Frames(15);
    Together(jail);
    CHECK(other.native.follows.empty());
    CHECK(home.native.nativeMoves == 1);
    CHECK(away.native.nativeMoves <= 2);
}

TEST_CASE_METHOD(TravelGames, "Fast travel asks every living owner exactly once and names a blocker",
                 "[travel][fast-travel][req:features/travel:R1][req:party/the-partys:R7]")
{
    away.native.markers.emplace(88, road);
    away.native.queue = QueuedMove{{}, 88};
    PlayerId blocker{};
    SECTION("A combatant stops the party")
    {
        blocker = cy;
        other.native.conditions->combat = true;
    }
    SECTION("The host cannot carry its load")
    {
        blocker = ana;
        home.native.conditions->encumbered = true;
    }
    SECTION("A falling traveller")
    {
        blocker = ben;
        away.native.conditions->airborne = true;
    }
    SECTION("Clear to go")
    {
        blocker = {};
    }
    Frames(24);
    CHECK(home.native.checks == 1);
    CHECK(away.native.checks == 1);
    CHECK(other.native.checks == 1);
    if (blocker == PlayerId{})
    {
        Together(road);
        CHECK(away.native.nativeMoves == 1);
        CHECK(home.native.nativeMoves == 1);
    }
    else
    {
        Together(inn);
        CHECK(away.native.cancelled == 1);
        CHECK(away.native.nativeMoves == 0);
        CHECK(home.native.nativeMoves == 0);
        CHECK(other.native.nativeMoves == 0);
        CHECK(home.native.follows.empty());
        CHECK(other.native.follows.empty());
        const auto lines = host.Tools().DrainChat();
        REQUIRE_FALSE(lines.empty());
        CHECK(lines.back().system);
        CHECK(lines.back().text.find("fast travel") != std::string::npos);
        CHECK(lines.back().text.find(host.Tools().Name(blocker)) != std::string::npos);
        if (blocker == cy)
            CHECK(lines.back().text.find("combat") != std::string::npos);
    }
}

TEST_CASE_METHOD(TravelGames, "A guest stage accepted before the last fast travel answer still reaches the story",
                 "[travel][fast-travel][scripts][system-quests][req:party/each-players-own:R9]")
{
    away.native.markers.emplace(88, road);
    away.native.queue = QueuedMove{{}, 88};
    for (int i = 0; i < 12 && !away.native.checks; ++i)
        Frames(1);
    REQUIRE(away.native.checks == 1);
    REQUIRE(other.native.checks == 1);
    if (!home.native.checks)
        Frames(1);
    REQUIRE(home.native.checks == 1);

    const StageRequest stage{kVampireQuest, 0x5c625, 25};
    home.scripts.links.insert({stage.source, stage.quest});
    home.scripts.stages.insert({stage.quest, stage.stage});
    ScriptAction order{ScriptOp::Stage, ben, second};
    order.stage = stage;
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestScriptAction>(order));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    away.native.loading = true;
    Frames(1);
    REQUIRE(home.scripts.advanced == std::vector{stage});

    // The host started the trip before the guest heard. A personal script sends this only once.
    const auto calls = guest.ScriptInput();
    const auto cause = calls->Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(cause);
    const StageRequest next{stage.source, stage.quest, 30};
    home.scripts.stages.insert({next.quest, next.stage});
    calls->RequestStage(*cause, next.source, next.quest, next.stage);
    Frames(10);
    REQUIRE(away.native.Here() == inn);
    REQUIRE(host.ScriptInput()->View()->party.at(1).travelling);
    CHECK(home.scripts.advanced == std::vector{stage});
    away.native.loading = false;
    Frames(22);
    Together(road);
    REQUIRE_FALSE(host.ScriptInput()->View()->party.at(1).travelling);
    CHECK(home.scripts.advanced == std::vector{stage, next});
}

TEST_CASE_METHOD(TravelGames, "A dead guest neither blocks fast travel nor stays behind",
                 "[travel][death][req:features/travel:R1]")
{
    host.SetPlayer(ben, {second, false});
    away.native.conditions->combat = true;
    home.native.markers.emplace(72, road);
    home.native.queue = QueuedMove{{}, 72};
    Frames(20);
    Together(road);
    CHECK(away.native.checks == 0);
    CHECK_FALSE(host.HostItems()->Player(ben).alive);
    CHECK(away.native.nativeMoves == 1);
}

TEST_CASE_METHOD(TravelGames, "A gather brings both players onto the caller and renews all three overlap pairs",
                 "[travel][req:features/tools:R6][req:features/travel:R3][req:party/between-players:R5]")
{
    DressPlayers();
    const bool acrossCells = GENERATE(false, true);
    auto spot = acrossCells ? cave : inn;
    spot.place.x += 230;
    spot.place.yaw = -1.1f;
    away.native.Stand(spot);
    home.playback.player->x = 3000;
    other.playback.player->x = -2000;
    Frames(24);
    for (const auto* game : {&home, &away, &other})
        CHECK(game->overlaps.groups.empty());

    guest.Trips().Gather();
    Frames(20);
    Together(spot);
    CopiesAt(spot);
    CHECK(away.native.nativeMoves == 0);
    CHECK(home.native.nativeMoves == 1);
    CHECK(other.native.nativeMoves == 1);
    for (const auto* game : {&home, &away, &other})
        CHECK(game->overlaps.groups.size() == 3);

    other.playback.player->x += 150;
    Frames(24);
    for (const auto* game : {&home, &away, &other})
        CHECK(game->overlaps.groups.size() == 1);
    home.playback.player->x -= 150;
    Frames(24);
    for (const auto* game : {&home, &away, &other})
        CHECK(game->overlaps.groups.empty());
}

TEST_CASE_METHOD(TravelGames, "A joining guest follows the host's current position without moving anyone else",
                 "[travel][leash][req:features/travel:R2][req:features/travel:R3]")
{
    DressPlayers();
    const bool outdoor = GENERATE(false, true);
    if (outdoor)
        Outdoors();
    auto hostSpot = outdoor ? road : inn;
    hostSpot.place.x += 350;
    home.native.Stand(hostSpot);
    Frames(18);
    auto start = cave;
    if (outdoor)
        start = {road.space, {SubjectId{0x112}, 16484, 100, 0}};
    const auto moves = home.native.nativeMoves;
    TravelingGame joining{PlayerId{17}, {SubjectId{90}, LifeId{1}}, start};
    REQUIRE(host.Join(PlayerId{17}, {{SubjectId{90}, LifeId{1}}}));
    for (unsigned i = 0; i < 15; ++i)
    {
        for (auto& packet : joining.game.Outgoing())
            host.Bind(PlayerId{17}).Receive(std::move(packet.bytes));
        home.Frame(++now);
        for (auto& packet : host.Outgoing())
            if (packet.destination == PlayerId{17})
                joining.game.Bind(ana).Receive(std::move(packet.bytes));
        joining.Frame(now);
    }
    CHECK(joining.native.Here() == hostSpot);
    CHECK(joining.native.nativeMoves == 1);
    CHECK(joining.game.Trips().LeashSeconds() == 0);
    CHECK(home.native.nativeMoves == moves);
    CHECK(joining.playback.positions.at(first.actor) == hostSpot.place);
    CHECK(joining.copies.actors.at(first.actor).hands == Dressed(first).hands);
    CHECK(joining.copies.actors.contains(second.actor));
    CHECK(joining.copies.actors.contains(thirdTraveler.actor));
}

TEST_CASE_METHOD(TravelGames, "A second door supersedes a follower's pending native move",
                 "[travel][req:features/travel:R1]")
{
    away.native.loading = true;
    home.native.queue = QueuedMove{cave, 0, true};
    Frames(9);
    REQUIRE(away.native.queue);
    CHECK(away.native.follows.size() == 1);
    CHECK(away.native.nativeMoves == 0);
    home.native.queue = QueuedMove{jail, 0, true};
    Frames(10);
    CHECK(away.native.cancelled == 1);
    away.native.loading = false;
    Frames(12);
    Together(jail);
    CHECK(away.native.nativeMoves == 1);
    CHECK(home.native.nativeMoves == 2);
    CHECK(away.native.follows.size() == 2);
}

TEST_CASE_METHOD(TravelGames, "A map refusal before a move is queued names the player once",
                 "[travel][fast-travel][req:features/travel:R1]")
{
    away.native.conditions->encumbered = true;
    static_cast<void>(host.Tools().DrainChat());
    guest.Trips().Gate()->MapRefused();
    Frames(8);
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().text.find(host.Tools().Name(ben)) != std::string::npos);
    CHECK(lines.front().text.find("carrying too much") != std::string::npos);
    Together(inn);
    CHECK(away.native.checks == 1);
    CHECK(other.native.checks == 0);
    CHECK(home.native.follows.empty());
}

TEST_CASE_METHOD(TravelGames,
                 "A scripted fast travel signals each game once and leaves the fare to the actual script debit",
                 "[travel][fast-travel][req:features/travel:R1][req:party/party-payment:R4]")
{
    // A carriage's actual debit comes from its world script and can be delayed past the travel.
    auto& inventory = *host.HostItems();
    REQUIRE(inventory.QuantityFor(ben, kGold, {Operation::WorldScript}) == 90);
    const auto old = other.native.signals.size();
    away.native.markers[900] = road;
    away.native.queue = QueuedMove{{}, 900};
    Frames(20);
    Together(road);
    REQUIRE(other.native.signals.size() == old + 1);
    CHECK(other.native.signals.back().fast);
    CHECK_FALSE(other.native.signals.back().leading);
    REQUIRE_FALSE(away.native.signals.empty());
    CHECK(away.native.signals.back().leading);
    CHECK(away.native.signals.back().trip == other.native.signals.back().trip);
    CHECK(inventory.QuantityFor(ben, kGold, {Operation::WorldScript}) == 90);
    inventory.Charge(ben, kGold, 21, {Operation::WorldScript});
    Frames(12);
    CHECK(home.items.bag[goldStack] == 23);
    CHECK(away.items.bag[goldStack] == 23);
    CHECK(other.items.bag[goldStack] == 23);
}

TEST_CASE_METHOD(TravelGames, "A story move already applied to every player leads nobody a second time",
                 "[travel][req:party/who-the-player-is:R6]")
{
    for (auto* game : {&home, &away, &other})
    {
        game->native.queue = QueuedMove{cave};
        game->game.Trips().Gate()->Mirrored(*game->native.queue);
    }
    Frames(15);
    Together(cave);
    CHECK(home.native.follows.empty());
    CHECK(away.native.follows.empty());
    CHECK(other.native.follows.empty());
    CHECK(away.native.nativeMoves == 1);
}

TEST_CASE_METHOD(TravelGames, "A second load places the same player copies at once and renews overlap",
                 "[travel][copy-step][req:features/travel:R3][req:party/between-players:R5]")
{
    DressPlayers();
    REQUIRE(home.copies.actors.contains(second.actor));
    REQUIRE(away.copies.actors.contains(first.actor));
    const auto hostCopy = away.copies.actors.at(first.actor).key.registration;
    const auto guestCopy = home.copies.actors.at(second.actor).key.registration;
    for (const auto& target : {jail, cave})
    {
        home.native.queue = QueuedMove{target, 0, true};
        Frames(20);
        Together(target);
        CopiesAt(target);
        CHECK(away.copies.actors.at(first.actor).key.registration == hostCopy);
        CHECK(home.copies.actors.at(second.actor).key.registration == guestCopy);
        CHECK(away.playback.positions.at(first.actor) == target.place);
        CHECK(home.playback.positions.at(second.actor) == target.place);
        CHECK(away.playback.landings.at(first.actor) == target.place);
        CHECK(home.playback.landings.at(second.actor) == target.place);
    }
}

TEST_CASE_METHOD(TravelGames, "A held door belongs to the world that asked for it",
                 "[travel][req:features/travel:R1][req:general/once:R1]")
{
    away.native.queue = QueuedMove{cave, 0, true};
    away.Frame(now += 16);
    REQUIRE(away.native.queue);
    SECTION("Leaving before the host replies clears the exact native move")
    {
        REQUIRE(guest.ReleaseWorld());
        CHECK_FALSE(away.native.queue);
        CHECK(away.native.cancelled == 1);
        CHECK(away.native.nativeMoves == 0);
    }
    SECTION("A new native slot has already replaced the held one")
    {
        away.native.queue = QueuedMove{road};
        REQUIRE(guest.ReleaseWorld());
        CHECK(away.native.queue == QueuedMove{road});
        CHECK(away.native.cancelled == 0);
    }
}

TEST_CASE_METHOD(TravelGames, "A fast travel press reaching the host after death is answered once",
                 "[travel][fast-travel][req:features/travel:R1]")
{
    away.native.markers.emplace(92, road);
    away.native.queue = QueuedMove{{}, 92};
    away.Frame(now += 16);
    REQUIRE(away.native.queue);
    host.SetPlayer(ben, {second, false});
    Frames(10);
    CHECK_FALSE(away.native.queue);
    CHECK(away.native.cancelled == 1);
    CHECK(away.native.nativeMoves == 0);
    CHECK(home.native.follows.empty());
    CHECK(other.native.follows.empty());
}

TEST_CASE_METHOD(TravelGames, "A player's copy holds its owner's spell after party travel",
                 "[equipment][hand-spell][travel][req:features/travel:R1][req:features/actors:E5]")
{
    auto owner = Dressed(first);
    owner.hands = {.leftSpell = 0x12FCD};
    host.Actors().Report(owner);
    Frames(12);
    auto& shown = away.copies.actors.at(first.actor);
    REQUIRE(shown.hands == owner.hands);
    const auto key = shown.key;
    home.native.queue = QueuedMove{jail, 0, true};
    Frames(12);
    Together(jail);
    away.copies.Rebuild(first.actor);
    REQUIRE(shown.hands.leftSpell == 0);
    guest.Actors().Changed({key, shown.key});
    Frames(12);
    CHECK(shown.key.registration == key.registration);
    CHECK(shown.key.model != key.model);
    CHECK(shown.hands == owner.hands);
}

TEST_CASE_METHOD(TravelGames, "The story moves each player to the vision and back without starting another journey",
                 "[travel][cutscene][body][req:party/who-the-player-is:R6][req:features/travel:R3]")
{
    const auto stage = [&](const Destination& place) {
        home.native.queue = QueuedMove{place};
        host.Trips().Gate()->Story(*home.native.queue);
        Frames(12);
    };
    const auto guestSignals = away.native.signals.size();
    away.native.dialogue = true;
    away.native.loading = true;
    stage(cave);
    CHECK(home.native.Here() == cave);
    CHECK(other.native.Here() == cave);
    REQUIRE(away.native.queue);
    auto actual = inn;
    actual.place.y += 4;
    home.native.landing = actual;
    stage(inn);
    Frames(620);
    CHECK(away.native.nativeMoves == 0);
    CHECK(away.native.cancelled == 0);
    CHECK(away.native.fallbacks == 0);
    away.native.loading = false;
    Frames(30);
    Together(actual);
    CHECK_FALSE(away.native.dialogue);
    CHECK(home.native.follows.empty());
    CHECK(home.native.nativeMoves == 2);
    CHECK(other.native.nativeMoves == 2);
    CHECK(away.native.nativeMoves == 2);
    REQUIRE(away.native.follows.size() == 2);
    CHECK(away.native.follows.front() == cave);
    CHECK(away.native.follows.back() == actual);
    REQUIRE(away.native.signals.size() == guestSignals + 2);
    CHECK_FALSE(away.native.signals[guestSignals].leading);
    CHECK_FALSE(away.native.signals.back().leading);
    REQUIRE(home.native.signals.size() == 2);
    CHECK(home.native.signals.back().leading);
}

TEST_CASE_METHOD(TravelGames, "The host's vision moves everyone even inside the same room",
                 "[travel][cutscene][req:party/who-the-player-is:R6]")
{
    auto target = inn;
    target.place.x += 800;
    home.native.loading = true;
    home.native.queue = QueuedMove{target};
    host.Trips().Gate()->Story(*home.native.queue);
    Frames(12);
    CHECK(home.native.Here() == inn);
    CHECK(away.native.Here() == target);
    CHECK(other.native.Here() == target);
    home.native.loading = false;
    Frames(10);
    Together(target);
    CHECK(away.native.nativeMoves == 1);
}

TEST_CASE_METHOD(TravelGames, "A scripted guest move starts on its own player and a change of place follows that player",
                 "[travel][body][req:party/who-the-player-is:R6][req:features/travel:R1]")
{
    auto lever = inn;
    lever.place.x += 400;
    host.MoveGuest({world, ben, first, jail});
    host.MoveGuest({WorldId{12}, ben, second, jail});
    host.MoveGuest({world, ben, second, lever});
    Frames(14);
    REQUIRE(away.native.follows == std::vector{lever});
    CHECK(away.native.Here() == lever);
    CHECK(home.native.Here() == inn);
    CHECK(other.native.Here() == inn);
    away.native.landing = jail;
    host.MoveGuest({world, ben, second, cave});
    Frames(18);
    Together(jail);
    REQUIRE_FALSE(away.native.signals.empty());
    CHECK(away.native.signals.back().leading);
    CHECK_FALSE(home.native.signals.back().leading);
}

TEST_CASE_METHOD(TravelGames, "A guest waiting for a script destination only needs recall when the cell is missing",
                 "[travel][body][req:features/travel:R2][req:party/who-the-player-is:R6]")
{
    const auto marker = cave;
    away.native.Stand(jail);
    away.native.unavailable = true;
    host.MoveGuest({world, ben, second, marker});
    Frames(601);
    CHECK(away.native.fallbacks == 0);
    away.native.unavailable = false;
    away.native.missing = marker;
    SECTION("The missing private marker brings only that guest back")
    {
        Frames(16);
        Together(inn);
        CHECK(away.native.fallbacks == 1);
        CHECK(away.native.follows == std::vector{inn});
        CHECK(home.native.follows.empty());
        CHECK(other.native.follows.empty());
    }
    SECTION("A new life cannot inherit the waiting move")
    {
        host.SetPlayer(ben, {{second.actor, LifeId{2}}, true});
        Frames(16);
        CHECK(away.native.fallbacks == 0);
        CHECK(away.native.follows.empty());
    }
}

TEST_CASE_METHOD(TravelGames, "A guest cannot turn a local MoveTo into a world story",
                 "[travel][cutscene][req:features/travel:R1][req:general/same-on-every-game:R4]")
{
    away.native.queue = QueuedMove{cave};
    guest.Trips().Gate()->Story(*away.native.queue);
    Frames(12);
    CHECK(away.native.cancelled == 1);
    CHECK(away.native.nativeMoves == 0);
    Together(inn);
}

TEST_CASE_METHOD(TravelGames, "The guest queues an exterior cell only between frames",
                 "[travel][engine-scheduling][req:features/travel:R1]")
{
    home.native.queue = QueuedMove{road, 0, true};
    Frames(12);
    Together(road);
    CHECK(away.native.follows == std::vector{road});
    CHECK(away.native.nativeMoves == 1);
    CHECK_FALSE(away.followedDuringUpdate);
    CHECK_FALSE(other.followedDuringUpdate);
}

TEST_CASE_METHOD(TravelGames, "A copy never steps towards the old room after the first frame in the new room",
                 "[travel][copy-step][req:features/movement:R1]")
{
    DressPlayers();
    const bool far = GENERATE(false, true);
    home.playback.player->x = far ? 3000.f : -930.f;
    home.playback.player->y = far ? 0.f : 500.f;
    Frames(24);
    const auto start = *home.playback.player;
    REQUIRE(away.playback.positions.at(first.actor) == start);

    auto target = cave;
    target.place.x = -1000;
    target.place.y = 500;
    home.native.queue = QueuedMove{target, 0, true};
    unsigned seen{};
    for (int i = 0; i < 80; ++i)
    {
        Frames();
        const auto& copy = away.playback.positions.at(first.actor);
        if (seen || copy.cell == target.place.cell)
        {
            CHECK(copy == target.place);
            ++seen;
        }
        else
            CHECK(copy == start);
    }
    CHECK(seen >= 60);
    Together(target);
}

TEST_CASE_METHOD(TravelGames, "A door onto generated land settles by worldspace and grid before the next gather",
                 "[travel][req:features/travel:R1][req:features/travel:R3]")
{
    DressPlayers();
    auto spot = road;
    spot.place.x = -50;
    spot.place.cell = GeneratedCell(road.space, -1, 0);
    away.native.queue = QueuedMove{spot, 0, true};
    Frames(20);
    Together(spot);
    CopiesAt(spot);
    for (const auto& member : host.ScriptInput()->View()->party)
        CHECK_FALSE(member.travelling);

    spot.place.y += 180;
    away.native.Stand(spot);
    guest.Trips().Gather();
    Frames(20);
    Together(spot);
    CopiesAt(spot);
    for (const auto* game : {&home, &away, &other})
        CHECK(game->overlaps.groups.size() == 3);
}

TEST_CASE_METHOD(TravelGames, "A load leaves the placed resident behind and replaces only the temporary guard",
                 "[travel][copies][req:general/same-on-every-game:R3][req:features/travel:R1]")
{
    constexpr uint32_t vilkas = 0x1a694;
    constexpr uint32_t temporary = 0xff001122;
    const auto resident = NpcSubject(vilkas);
    const auto sentry = NpcSubject(temporary);
    DressPlayers();
    home.copies.population = std::vector<NpcObservation>{{vilkas, 21, Dressed({})}, {temporary, 22, Dressed({})}};
    home.playback.locations[21] = inn.place;
    home.playback.locations[22] = inn.place;
    Frames(24);
    const auto old = away.copies.visible.at(resident);
    REQUIRE(old.form == vilkas);
    REQUIRE(away.copies.created.at(sentry) == CopyKind::Created);
    const auto original = away.copies.visible.at(sentry);
    const auto creations = std::ranges::count(away.copies.calls, BuildStep::Create);

    const bool guestLeads = GENERATE(false, true);
    home.native.loading = guestLeads;
    (guestLeads ? away : home).native.queue = QueuedMove{cave, 0, true};
    Frames(10);
    REQUIRE(away.native.Here() == cave);
    if (guestLeads)
    {
        REQUIRE(home.native.Here() == inn);
        CHECK(away.copies.visible.at(sentry) == original);
        home.native.loading = false;
    }
    home.copies.population->clear();
    Frames(24);
    Together(cave);
    CopiesAt(cave);
    CHECK(std::ranges::count(away.copies.calls, BuildStep::Create) == creations);
    CHECK_FALSE(away.copies.actors.contains(sentry));
    CHECK_FALSE(guest.Movement().Current(sentry));
    CHECK(away.copies.deleted.count(sentry) == 1);
    CHECK(away.playback.positions.at(resident).cell == inn.place.cell);
    CHECK(away.copies.hidden.contains(vilkas));
    CHECK_FALSE(away.copies.deleted.contains(resident));
    CHECK_FALSE(AllowActivity(guest.Actors().Status().get(), old, true, Activity::Ai));

    // The game can reuse a temporary form. It must have one new life in the new room.
    home.copies.population->push_back({temporary, 23, Dressed({})});
    home.playback.locations[23] = cave.place;
    Frames(24);
    CHECK(away.copies.visible.at(sentry).body != original.body);
    CHECK(away.playback.positions.at(sentry) == cave.place);
    CHECK(std::ranges::count(away.copies.calls, BuildStep::Create) == creations + 1);

    home.native.queue = QueuedMove{inn, 0, true};
    Frames(10);
    *home.copies.population = {{vilkas, 24, Dressed({})}};
    home.playback.locations[24] = inn.place;
    home.playback.locations[24].x += 100;
    Frames(24);
    away.copies.FinishModel(vilkas);
    Frames(12);
    Together(inn);
    const auto current = away.copies.visible.at(resident);
    CHECK(current.form == old.form);
    CHECK(current.registration != old.registration);
    CHECK(away.playback.positions.at(resident) == home.playback.locations.at(24));
    CHECK_FALSE(away.copies.actors.contains(sentry));
}

TEST_CASE_METHOD(TravelGames, "An NPC discovered on the host frame that receives a follower arrival reaches it once",
                 "[travel][copies][req:general/same-on-every-game:R3]")
{
    constexpr uint32_t form = 0xff002200;
    const auto id = NpcSubject(form);
    DressPlayers();
    away.native.loading = true;
    home.native.queue = QueuedMove{cave, 0, true};
    Frames(12);
    REQUIRE(home.native.Here() == cave);
    REQUIRE(away.native.Here() == inn);
    const auto creations = std::ranges::count(away.copies.calls, BuildStep::Create);
    away.native.loading = false;
    Frames();
    REQUIRE(away.native.Here() == cave);
    // The guest has sent its landing. The host takes it on the same frame as its next census.
    REQUIRE(host.ScriptInput()->View()->party.at(1).travelling);
    home.copies.population = std::vector<NpcObservation>{{form, 35, Dressed({})}};
    home.playback.locations[35] = cave.place;
    home.playback.locations[35].x += 20;
    now += 160;
    Frames();
    CHECK_FALSE(host.ScriptInput()->View()->party.at(1).travelling);
    REQUIRE(host.ScriptInput()->View()->targets.at(form).actor == id);
    Frames(24);
    CHECK(std::ranges::count(away.copies.calls, BuildStep::Create) == creations + 1);
    CHECK(away.copies.visible.contains(id));
    CHECK(away.playback.positions.at(id) == home.playback.locations.at(35));
}

TEST_CASE_METHOD(TravelGames, "A follower appearing on a guest leader's landing spot yields until it steps away",
                 "[travel][followers][req:features/travel:R3][req:party/between-players:R5]")
{
    constexpr uint32_t form = 0xff001122;
    const auto id = NpcSubject(form);
    away.native.queue = QueuedMove{cave, 0, true};
    Frames(14);
    Together(cave);
    auto& npc = home.followers.Add(form, {});
    npc.place = cave;
    home.copies.population = std::vector<NpcObservation>{{form, npc.ref.handle, Dressed({}), true}};
    auto& position = home.playback.locations[npc.ref.handle];
    position = cave.place;
    Frames(20);
    REQUIRE(away.followers.tracked.at(id) == away.copies.actors.at(id).key.body);
    const auto pair = std::pair{uint64_t{}, away.copies.actors.at(id).key.registration};
    for (int i = 0; i < 30; ++i)
    {
        Frames();
        CHECK(away.native.Here() == cave);
        CHECK(away.playback.positions.at(id) == cave.place);
        CHECK(away.overlaps.spots.contains(pair));
        CHECK(away.overlaps.groups.size() == 1);
    }
    position.x += 120;
    Frames(20);
    CHECK(away.overlaps.groups.empty());
}

TEST_CASE_METHOD(TravelGames, "Travelling ends a guest's conversation and the guest can join the next speaker",
                 "[travel][dialogue][req:features/travel:R1][req:features/dialogue:R5]")
{
    DressPlayers();
    host.Actors().Report(Dressed(guard));
    Frames(16);
    REQUIRE(away.copies.actors.contains(guard.actor));
    guest.Conversations().Vote({DialogueAction::Talk, second, guard});
    Frames(8);
    REQUIRE(away.menu.screen.open);
    REQUIRE_FALSE(away.menu.drawn.empty());
    REQUIRE(home.menu.reading.active);
    REQUIRE_FALSE(home.menu.screen.open);
    REQUIRE(guest.Conversations().Current().participants == std::vector{ben});
    const auto old = away.menu.display.turn.conversation;

    // Even if the host's native dialogue manager has not cleared yet, a guest leaves at departure.
    home.native.loading = true;
    home.native.queue = QueuedMove{cave, 0, true};
    Frames(10);
    REQUIRE(away.native.Here() == cave);
    REQUIRE(other.native.Here() == cave);
    REQUIRE_FALSE(away.menu.screen.open);
    CHECK_FALSE(home.menu.reading.active);
    CHECK(home.menu.ends == 1);
    host.Actors().RetireNpc(guard);
    home.native.loading = false;
    Frames(16);
    Together(cave);
    REQUIRE_FALSE(away.copies.actors.contains(guard.actor));

    home.native.queue = QueuedMove{inn, 0, true};
    Frames(16);
    Together(inn);
    const ActorLife next{guard.actor, LifeId{43}};
    host.Actors().Report(Dressed(next));
    Frames(16);
    REQUIRE(away.copies.actors.at(guard.actor).key.body == next);
    host.Conversations().Vote({DialogueAction::Talk, first, next});
    Frames(8);
    REQUIRE_FALSE(home.menu.drawn.empty());
    guest.Conversations().Vote({DialogueAction::Talk, second, next});
    Frames(8);
    REQUIRE(away.menu.screen.open);
    CHECK(away.menu.display.speaker == next);
    CHECK(away.menu.display.turn.conversation != old);
    CHECK(away.menu.drawn == home.menu.drawn);
    CHECK(guest.Conversations().Current().participants == std::vector{ana, ben});
    CHECK(home.menu.starts.size() == 2);

    away.native.queue = QueuedMove{cave, 0, true};
    Frames(16);
    Together(cave);
    CHECK_FALSE(home.menu.screen.open);
    CHECK_FALSE(away.menu.screen.open);
    CHECK_FALSE(home.menu.reading.active);
    CHECK(guest.Conversations().Current().participants.empty());
    CHECK(home.menu.ends == 2);
}

TEST_CASE_METHOD(TravelGames, "A story script's clear of temp effects reaches each player after its vision trip lands",
                 "[travel][world][visual][cutscene][req:general/same-on-every-game:R2]")
{
    // MQ206 stage 20 moves the player into the vision, waits 0.001 s and calls Game.ClearTempEffects (41398).
    // The pickaxe's enchant glow comes back with its 3D on each landing (19730), so a clear landing first misses it.
    constexpr uint32_t pickaxe = 0x1019d3, glow = 0x5d608;
    for (auto* world : {&home.objects, &away.objects, &other.objects})
        world->enchanted[pickaxe] = glow;
    away.native.loading = true;
    home.native.queue = QueuedMove{cave};
    host.Trips().Gate()->Story(*home.native.queue);
    Frames(4);
    REQUIRE(home.native.Here() == cave);
    REQUIRE(home.objects.Glowing(pickaxe));
    home.objects.ClearEffects();
    host.Objects().Inputs()->Visual({.stop = true, .clear = true});
    guest.Objects().Inputs()->Visual({.stop = true, .clear = true});
    CHECK(guest.Objects().Inputs()->Drain().empty());
    Frames(12);
    CHECK(other.native.Here() == cave);
    CHECK_FALSE(other.objects.Glowing(pickaxe));
    CHECK(away.objects.clears == 0);
    away.native.loading = false;
    Frames(30);
    Together(cave);
    CHECK_FALSE(away.objects.Glowing(pickaxe));
    CHECK(away.objects.clears == 1);
    CHECK(other.objects.clears == 1);
    CHECK(home.objects.clears == 1);
    CHECK(away.objects.draws.empty());
}
