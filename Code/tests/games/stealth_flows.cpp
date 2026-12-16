#include <fake/FightGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(FightGames, "A guest's bump, light and muffle reach the host's copy",
                 "[stealth][actor-state][req:features/stealth:R1]")
{
    guest.stealth.local = Exposure{second, 100, 37, .25f};
    Frames();
    CHECK(home.stealth.received.at(second.actor) == *guest.stealth.local);
    REQUIRE(guest.actors.actors.contains(guard.actor));
    CHECK_FALSE(home.stealth.received.contains(guard.actor));
    CHECK(guest.stealth.received.empty());
    CHECK(guest.stealth.scans.empty());
    CHECK_FALSE(home.stealth.scans.contains(guard.actor));
    // 38603 -> 37711 can try to replace the owner's bump with a replayed swing.
    auto& copy = home.stealth.received.at(second.actor);
    if (StealthCallbacks::AcceptNoise(home.actors.created.at(second.actor) == CopyKind::Player))
        copy.noise = 20;
    CHECK(copy.noise == 100);
    guest.stealth.local->noise = 0;
    guest.stealth.local->light = 4;
    Frames();
    CHECK(home.stealth.received.at(second.actor) == *guest.stealth.local);
    host.Leave(ben);
    Frames();
    CHECK(home.stealth.received.empty());
}

TEST_CASE_METHOD(FightGames, "Bumping another player stays quiet, bumping the guard alerts the host",
                 "[stealth][bump][req:party/between-players:R5]")
{
    guest.stealth.local = Exposure{second, 0, 37, 1.f};
    const auto bump = [&](ActorLife aBody) {
        const bool player = guest.actors.created.at(aBody.actor) == CopyKind::Player;
        if (StealthCallbacks::AcceptNoise(player))
            guest.stealth.local->noise = 100;
        Frames();
        return home.stealth.received.at(second.actor).noise;
    };
    CHECK(bump(first) == 0);
    CHECK(bump(guard) == 100);
}

TEST_CASE_METHOD(FightGames, "A guest's eye follows the host's witnesses and combat groups alone",
                 "[stealth][eye][req:features/stealth:R2]")
{
    auto& seen = home.stealth.witnesses[second.actor];
    seen.witnesses = {{guard, -20}};
    guest.stealth.witnesses[second.actor].witnesses = {{guard, 40, true}};
    Frames();
    REQUIRE(guest.stealth.eye);
    CHECK(guest.stealth.eye->Level == -20);
    CHECK(guest.stealth.Eye(false) == 0);
    seen.witnesses.front() = {guard, 31, true};
    Frames();
    CHECK(guest.stealth.eye->Level == 31);
    CHECK(guest.stealth.Eye(false) == 100);
    CHECK(guest.stealth.Eye(true) == 0);
    seen.stealth = 0.f;
    Frames();
    CHECK(guest.stealth.Eye(true) == 100);
    CHECK(guest.stealth.eye->Seeing == 1);
    seen.witnesses.front().teammate = true;
    Frames();
    CHECK(guest.stealth.eye->Level == EyeReading::kUnseen);
    CHECK(guest.stealth.Eye(false) == 0);
    seen.witnesses.front().teammate = false;
    seen.stealth = 79.7f;
    Frames();
    CHECK(guest.stealth.Eye(false) == 100);
    CHECK(guest.stealth.eye->Stealth == 79.7f);
    CHECK(guest.stealth.Eye(true) == 21);
    home.stealth.witnesses.clear();
    Frames();
    CHECK(guest.stealth.eye == EyeReading{.body = second});
    CHECK_FALSE(home.stealth.eye);
}

TEST_CASE_METHOD(FightGames, "Another player looking or forcing detection never opens the eye",
                 "[stealth][copies][req:party/between-players:R7]")
{
    JoinThird();
    home.stealth.witnesses[second.actor].witnesses = {{first, 50, true, true}, {third, 100, true, true}};
    home.stealth.witnesses[third.actor].witnesses = {{second, 100, true, true}};
    Frames();
    for (const auto& [game, witness] : {std::pair{&home, second}, std::pair{&guest, first}})
    {
        const bool player = game->actors.created.at(witness.actor) == CopyKind::Player;
        REQUIRE(player);
        // A fresh pass must replace even an old positive answer, including all its sight flags.
        const bool hidden = StealthCallbacks::HidePass(true, player, true, true);
        CHECK(StealthCallbacks::Pass(hidden, {50, true, true, 1}) == DetectionPass{});
    }
    CHECK(StealthCallbacks::HidePass(true, false, true, true));
    CHECK(StealthCallbacks::HidePass(false, true, true, false));
    // 37765 can also force 100 without a new pass. The host's guest meter excludes both types.
    for (int frame = 0; frame < 180; ++frame)
    {
        Frames(1);
        REQUIRE(guest.stealth.eye == EyeReading{.body = second});
        REQUIRE(other.stealth.eye == EyeReading{.body = third});
    }
}

TEST_CASE_METHOD(FightGames, "A guard can lose sight of one guest and discover the other independently",
                 "[stealth][eye][req:party/each-players-own:R10][req:features/stealth:R1]")
{
    JoinThird();
    auto& one = home.stealth.witnesses[second.actor];
    auto& two = home.stealth.witnesses[third.actor];
    one.witnesses = {{guard, 31, true}};
    one.stealth = 0.f;
    two.witnesses = {{guard, -20, false}};
    for (int turn = 0; turn < 2; ++turn)
    {
        Frames();
        const auto& seen = turn ? other.stealth : guest.stealth;
        const auto& hidden = turn ? guest.stealth : other.stealth;
        REQUIRE(seen.eye);
        REQUIRE(hidden.eye);
        CHECK(seen.eye->Seeing == 1);
        CHECK(hidden.eye->Seeing == 0);
        CHECK(StealthCallbacks::StrikeLevel(&*seen.eye, guard) > 0);
        CHECK(StealthCallbacks::StrikeLevel(&*hidden.eye, guard) < 0);
        for (const bool combat : {false, true})
        {
            CHECK(seen.Eye(combat) == 100);
            CHECK(hidden.Eye(combat) == 0);
        }
        std::swap(one, two);
    }
}

TEST_CASE_METHOD(FightGames, "An NPC fighting one player detects a different striker independently of the eye",
                 "[stealth][eye][req:features/stealth:R3][req:general/own-game-first:R3]"
                 "[req:general/same-on-every-game:R4]")
{
    JoinThird();
    const ActorLife wolf{SubjectId{999}, LifeId{1}};
    host.Actors().Report(Dressed(wolf));
    auto& watched = home.stealth.witnesses[second.actor];
    watched.witnesses = {{guard, -12}, {wolf, 50, true}};
    home.stealth.witnesses[third.actor].witnesses = {{guard, 50, true}};
    Frames();
    REQUIRE(guest.stealth.eye);
    REQUIRE(other.stealth.eye);
    const auto seen = [&](const Fighter& aPlayer) {
        return StealthCallbacks::StrikeLevel(&*aPlayer.stealth.eye, guard) > 0;
    };
    CHECK_FALSE(seen(guest));
    CHECK(seen(other));
    watched.witnesses.front().level = 12;
    Frames();
    CHECK(seen(guest));
    CHECK(guest.stealth.eye->Level == 50);
    CHECK(StealthCallbacks::StrikeLevel(&*guest.stealth.eye, {guard.actor, LifeId{99}}) <= 0);
    host.SetPlayer(ben, {{second.actor, LifeId{2}}});
    home.stealth.witnesses.clear();
    Frames();
    CHECK_FALSE(guest.stealth.eye);
}

TEST_CASE_METHOD(FightGames, "A moving guest earns Sneak use near an unaware witness, never once detected",
                 "[stealth][eye][experience][req:features/stealth:R2]")
{
    auto& seen = home.stealth.witnesses[second.actor];
    seen.witnesses = {{guard, -20, true}};
    // The guest's own NPC copy has an unseen pass with no Seen flag.
    guest.stealth.witnesses[second.actor].witnesses = {{guard, EyeReading::kUnseen, false}};
    Frames();
    REQUIRE(guest.stealth.eye);
    guest.stealth.Sneak(1.f, true);
    const auto initial = guest.stealth.sneakUse;
    CHECK(initial == .5f);
    guest.stealth.Sneak(1.f, false);
    CHECK(guest.stealth.sneakUse == initial);
    for (const int level : {-1, 0, 1})
    {
        seen.witnesses.front().level = level;
        Frames();
        REQUIRE(guest.stealth.eye->Level == level);
        guest.stealth.Sneak(1.f, true);
        CHECK(guest.stealth.sneakUse == initial + .5f);
    }
    seen.witnesses.front() = {guard, -20, false};
    Frames();
    guest.stealth.Sneak(1.f, true);
    CHECK(guest.stealth.sneakUse == initial + .5f);
    seen.witnesses.front() = {guard, -20, true};
    Frames();
    guest.stealth.Sneak(1.f, true);
    CHECK(guest.stealth.sneakUse == initial + 1.f);
    CHECK(home.stealth.sneakUse == 0.f);
}

TEST_CASE_METHOD(FightGames, "One guest's detection jobs never wake the party's whole witness list", "[stealth][eye][req:features/stealth:R2]")
{
    JoinThird();
    auto& senses = home.stealth;
    senses.passes.emplace();
    // Start just after an idle refresh.
    const auto before = senses.scans[third.actor];
    for (unsigned i = 0; i < 12 && senses.scans[third.actor] == before; ++i)
        Frames(1);
    REQUIRE(senses.scans[third.actor] > before);
    senses.scans.clear();
    for (unsigned i = 0; i < 6; ++i)
    {
        senses.passes->insert(second.actor);
        Frames(1);
    }
    CHECK(senses.scans[second.actor] == 3);
    CHECK(senses.scans[third.actor] == 0);
    Frames(5);
    CHECK(senses.scans[third.actor] == 1);
}

TEST_CASE("Light still changes after a guest's movement stream closes at rest", "[stealth][movement][req:features/stealth:R1]")
{
    FightGames games(true);
    auto& guest = games.guest;
    const auto& received = games.home.stealth.received;
    guest.playback.player = Location{cup};
    guest.stealth.local = Exposure{second, 0, 30, 1.f};
    games.Frames(6);
    const auto* track = guest.game.Movement().Current(second.actor);
    REQUIRE(track);
    REQUIRE(track->resting);
    const auto rest = track->latest;
    REQUIRE(received.at(second.actor).light == 30);
    for (int i = 0; i < 5; ++i)
    {
        guest.stealth.local->light = 10 + i;
        games.Frames(2);
        CHECK(received.at(second.actor).light == 30);
    }
    games.Frames(10);
    CHECK(received.at(second.actor).light == 14);
    REQUIRE(guest.game.Movement().Current(second.actor));
    CHECK(guest.game.Movement().Current(second.actor)->latest == rest);
    guest.stealth.local->movementNoise = .5f;
    games.Frames(4);
    CHECK(received.at(second.actor).movementNoise == .5f);
}

TEST_CASE("The host sees a moving guest enter light before the reliable repair", "[stealth][movement][req:features/stealth:R1]")
{
    FightGames games(true);
    auto& guest = games.guest;
    guest.stealth.local = Exposure{second, 0, 7, 1.f};
    guest.playback.player = Location{cup};
    games.Frames(4);
    REQUIRE(games.home.stealth.received.at(second.actor).light == 7);
    guest.stealth.local->light = 66;
    for (unsigned i = 0; i < 8; ++i)
    {
        guest.playback.player->x += 4;
        games.Frames(1);
    }
    CHECK(games.home.stealth.received.at(second.actor).light == 66);
}
