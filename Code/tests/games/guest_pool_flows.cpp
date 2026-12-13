#include <algorithm>
#include <array>
#include <fake/FakeTime.h>
#include <fake/SaveGames.h>
#include <join/Images.h>
#include <join/PartyArchive.h>
#include <join/rules/SaveRequests.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
PersonalState SavedGuest(const SaveAccess& aPoint)
{
    const auto bytes = WriteParty(aPoint);
    REQUIRE(bytes);
    const auto saved = ReadRecords(*bytes);
    REQUIRE(saved);
    const auto player = std::ranges::find(saved->characters, guestId, &Character::id);
    REQUIRE(player != saved->characters.end());
    REQUIRE(player->sheet);
    return player->sheet->personal;
}
} // namespace

TEST_CASE("A host reload restores the guest's pools at the save, even between full character reports",
          "[guest-pools][records][save][load][own-state][req:features/session:R2][req:features/session:R3]"
          "[req:party/each-players-own:R1][req:party/each-players-own:R6]")
{
    FakeTime clock;
    clock.local.processSeconds = 1000;
    SaveGames games(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &clock);
    games.brought.account = 202;
    games.brought.sheet = Trained();
    games.Arrive();

    auto learned = *games.brought.sheet;
    learned.spells.push_back(0x102030);
    learned.personal.damage = {-80, -60, -55};
    learned.personal.effects = {{0xfb99a, 0, 10, 90}};
    learned.personal.cooldowns[0xe40c8] = 100;
    games.guest.ReportCharacter(guestId, second, learned);
    games.Frame();
    PartyArchive archive;
    const auto pin = [&] {
        const auto records = archive.Publish(games.host);
        REQUIRE(records);
        return SaveAccess{SaveMode::Host, static_cast<uint64_t>(world), records, archive.TakeSamples()};
    };
    const auto injured = pin();
    REQUIRE(SavedGuest(injured).damage == learned.personal.damage);

    // Skyrim reports regeneration and later spending through the actor, without another skill or spell change.
    auto& actor = games.awayActors.player.emplace(Dressed(second));
    actor.state.health = {100, 25, 125};
    actor.state.magicka = {110, 30, 140};
    actor.state.stamina = {120, 20, 140};
    clock.local.processSeconds = 1003;
    games.now += 100;
    games.Frame(4);
    const auto recovered = pin();
    REQUIRE(recovered.records == injured.records);

    actor.state.health.current = 110;
    actor.state.magicka.current = 88;
    actor.state.stamina.current = 117.5f;
    clock.local.processSeconds = 1007;
    games.now += 100;
    games.Frame(4);
    const auto spent = pin();
    REQUIRE(spent.records == recovered.records);
    const std::array<float, 3> full{}, depleted{-15, -52, -22.5f};
    CHECK(SavedGuest(injured).damage == learned.personal.damage);
    CHECK(SavedGuest(recovered).damage == full);
    CHECK(SavedGuest(spent).damage == depleted);

    const bool earlier = GENERATE(true, false);
    if (earlier)
    {
        const auto bytes = WriteParty(recovered);
        REQUIRE(bytes);
        REQUIRE(games.writer.Write(ReadRecords(*bytes)));
    }
    else
        games.SaveNow();
    games.awayActors.player.reset();
    games.reader.afterEffects.damage = {-4, -5, -6};
    games.Resume(rewindWorld, games.writer.saved);
    games.Frame(32);
    REQUIRE(games.guest.Entry().phase == EntryPhase::Ready);
    REQUIRE(games.reader.sheet);
    CHECK(games.reader.sheet->spells == learned.spells);
    const auto& restored = games.reader.sheet->personal;
    REQUIRE(restored.effects.size() == 1);
    CHECK(restored.damage == (earlier ? full : depleted));
    CHECK(restored.effects.front().elapsed == (earlier ? 13 : 17));
    CHECK(restored.cooldowns.at(0xe40c8) == (earlier ? 97 : 93));
}

TEST_CASE_METHOD(SaveGames, "One unusable guest pool cannot undo recovery or spending in the others",
                 "[guest-pools][records][save][req:features/session:R2][req:party/each-players-own:R1]")
{
    brought.account = 202;
    brought.sheet = Trained();
    brought.sheet->personal.damage = {-80, -40, 0};
    Arrive();
    auto actor = Dressed(second);
    actor.state.health = {100, 25, 125};
    actor.state.magicka = GENERATE(ActorPool{110, -110, 0}, ActorPool{175, 0, 105}, ActorPool{110, 0, 111});
    actor.state.stamina = {120, 0, 60};
    guest.Actors().Report(actor);
    Frame(4);

    const std::array<float, 3> expected{0, -40, -60};
    const SaveAccess point{SaveMode::Host, static_cast<uint64_t>(world), host.SavingRecords(), host.SaveSamples()};
    CHECK(SavedGuest(point).damage == expected);
    host.Leave(ben);
    const auto offline = host.SavedCharacters(brought.account);
    REQUIRE(offline.size() == 1);
    REQUIRE(offline.front().sheet);
    CHECK(offline.front().sheet->personal.damage == expected);
}

TEST_CASE_METHOD(SaveGames, "A pool report alone reaches the save until the guest reports a newer sheet",
                 "[guest-pools][records][save][req:features/session:R2][req:features/session:R3]"
                 "[req:party/each-players-own:R1]")
{
    brought.account = 202;
    brought.sheet = Trained();
    Arrive();
    const auto saved = [&] {
        return SavedGuest({SaveMode::Host, static_cast<uint64_t>(world), host.SavingRecords(), host.SaveSamples()});
    };
    auto actor = Dressed(second);
    actor.state.health = {100, 0, 30};
    actor.state.magicka = {110, 0, 40};
    actor.state.stamina = {120, 0, 70};
    guest.Actors().Report(actor);
    Frame(4);
    REQUIRE(host.Actors().Status()->actors.at(second.actor).record.actor.state.health == actor.state.health);
    const std::array<float, 3> damage{-70, -70, -50};
    CHECK(saved().damage == damage);

    SECTION("A rejected sheet for another life cannot hide the pool observation")
    {
        guest.ReportCharacter(guestId, {second.actor, LifeId{99}}, *brought.sheet);
        Frame();
        CHECK(saved().damage == damage);
    }
    SECTION("Leaving before the next host save keeps the last observed damage")
    {
        host.Leave(ben);
        Frame(4);
        CHECK(saved().damage == damage);
    }
    SECTION("A fresh checkpoint can match the original sheet after regeneration")
    {
        guest.ReportCharacter(guestId, second, *brought.sheet);
        Frame();
        CHECK(saved().damage == brought.sheet->personal.damage);
    }
    SECTION("A full report supersedes the older actor observation")
    {
        auto newer = *brought.sheet;
        newer.spells.push_back(0x102030);
        newer.personal.damage = {-90, 0, -3};
        guest.ReportCharacter(guestId, second, newer);
        Frame();
        CHECK(saved().damage == newer.personal.damage);

        // A rejected appearance must not make the previous actor report newer than this sheet.
        actor.looks.race = 0;
        guest.Actors().Report(actor);
        Frame(4);
        CHECK(saved().damage == newer.personal.damage);
    }
}
